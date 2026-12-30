// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVScreenControllerPrivate.h"
#import <AudioToolbox/AudioToolbox.h>
#import "VVCommon.h"
#import "VVHelpController.h"
#import "VVKeychain.h"
#import "vv_h264.h"
#import <QuartzCore/QuartzCore.h>

#define VV_TOOLBAR_H 44
#define VV_MAX_ZOOM 4.0
#define VV_AUTOHIDE 3.0         // direct touch mode: seconds before the toolbar hides
#define VV_HANDLE_W 30
#define VV_HANDLE_H 60

@interface VVScreenController () <UIAlertViewDelegate>
@end

@implementation VVScreenController {
    VVKeyboardView *_keyboard;
    UIActivityIndicatorView *_spinner;
    UILabel *_status;
    UIBarButtonItem *_trackpadItem;
    UIAlertView *_passwordAlert;
    UIView *_info;              // connection details over the picture, nil when closed
    UILabel *_infoLabel;
    UIButton *_infoHelp;        // direct touch mode only: its toolbar has no help button
    NSTimer *_infoTimer;
    UIButton *_handle;          // brings the hidden toolbar back in direct touch mode
    NSInteger _heldButtons;     // Home / lock toolbar buttons under a finger
    NSString *_password;
    BOOL _passwordTyped;        // _password came from the prompt
    BOOL _savePassword;
    BOOL _fitMode;
    BOOL _haveZoom;
    BOOL _fullScreen;
    BOOL _suspended;            // reconnect when returning to the foreground
    CGSize _laidOutSize;
    CGFloat _keyboardHeight;
}

- (id)initWithServer:(VVServer *)server
{
    if ((self = [super init])) {
        _server = server;
        _password = VVKeychainPassword(server.identifier);
        _fitMode = server.scaleToFit;
        self.title = [server displayName];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // iOS 6 full screen layout
        self.wantsFullScreenLayout = YES;
#pragma clang diagnostic pop
    }
    return self;
}

- (void)dealloc
{
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [_session stop];
}

- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return (UIInterfaceOrientationMask)VVSupportedOrientations(); }
- (BOOL)shouldAutorotateToInterfaceOrientation:(UIInterfaceOrientation)o { return VVShouldRotate(o); }

#pragma mark - view

- (UIBarButtonItem *)item:(NSString *)icon label:(NSString *)label action:(SEL)action
{
    UIBarButtonItem *b = [[UIBarButtonItem alloc] initWithImage:VVIcon(icon) style:UIBarButtonItemStylePlain
                                                         target:self action:action];
    b.accessibilityLabel = L(label);
    return b;
}

// A toolbar button that reports press and release, so that it can be held.
- (UIBarButtonItem *)holdItem:(NSString *)icon label:(NSString *)label tag:(NSInteger)tag
{
    UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
    b.frame = CGRectMake(0, 0, 44, VV_TOOLBAR_H);
    b.tag = tag;
    b.showsTouchWhenHighlighted = YES;
    [b setImage:VVIcon(icon) forState:UIControlStateNormal];
    b.accessibilityLabel = L(label);
    [b addTarget:self action:@selector(hardwareDown:) forControlEvents:UIControlEventTouchDown];
    [b addTarget:self action:@selector(hardwareUp:) forControlEvents:UIControlEventTouchUpInside
                                                     | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
    return [[UIBarButtonItem alloc] initWithCustomView:b];
}

- (void)buildToolbar
{
    _trackpadItem = nil;
    _heldButtons = 0;
    NSMutableArray *items = [NSMutableArray array];
    [items addObject:[self item:@"close" label:@"tb.disconnect" action:@selector(disconnect)]];
    if (_direct) {
        [items addObject:[self holdItem:@"home" label:@"tb.home" tag:0]];
        [items addObject:[self holdItem:@"lock" label:@"tb.lock" tag:1]];
        [items addObject:[self item:@"keyboard" label:@"tb.keyboard" action:@selector(toggleKeyboard)]];
        [items addObject:[self item:@"info" label:@"tb.info" action:@selector(showInfo)]];
    } else {
        if (!_server.viewOnly) {
            [items addObject:[self item:@"keyboard" label:@"tb.keyboard" action:@selector(toggleKeyboard)]];
            _trackpadItem = [self item:@"pointer" label:@"tb.trackpad" action:@selector(toggleTrackpad)];
            [items addObject:_trackpadItem];
        }
        [items addObject:[self item:@"fit" label:@"tb.zoom" action:@selector(toggleZoom)]];
        if (!_server.viewOnly)
            [items addObject:[self item:@"clipboard" label:@"tb.clipboard" action:@selector(sendClipboard)]];
        [items addObject:[self item:@"info" label:@"tb.info" action:@selector(showInfo)]];
        [items addObject:[self item:@"help" label:@"help" action:@selector(showHelp)]];
    }
    NSMutableArray *spaced = [NSMutableArray array];
    for (UIBarButtonItem *item in items) {
        if ([spaced count])
            [spaced addObject:[[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace
                                                                             target:nil action:NULL]];
        [spaced addObject:item];
    }
    _toolbar.items = spaced;
}

- (void)setToolbarShown:(BOOL)shown
{
    _toolbar.hidden = !shown;
    _handle.hidden = shown || !_direct || !_session.connected;
    [self restartAutohide];
}

- (void)showToolbar { [self setToolbarShown:YES]; }

- (void)stopAutohide
{
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(autohide) object:nil];
}

- (void)restartAutohide
{
    [self stopAutohide];
    if (_direct && !_toolbar.hidden && !_heldButtons)
        [self performSelector:@selector(autohide) withObject:nil afterDelay:VV_AUTOHIDE
                      inModes:@[ NSRunLoopCommonModes ]];
}

- (void)autohide { [self setToolbarShown:NO]; }

- (void)hardwareDown:(UIButton *)b
{
    _heldButtons++;
    [self stopAutohide];
    [self hardwareButton:(int)b.tag down:YES];
}

- (void)hardwareUp:(UIButton *)b
{
    if (_heldButtons) _heldButtons--;
    [self hardwareButton:(int)b.tag down:NO];
    [self restartAutohide];
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    CGRect bounds = self.view.bounds;
    self.view.backgroundColor = [UIColor blackColor];

    _scroll = [[UIScrollView alloc] initWithFrame:bounds];
    _scroll.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _scroll.delegate = self;
    _scroll.scrollsToTop = NO;
    _scroll.bouncesZoom = YES;
    [self.view addSubview:_scroll];
    _screen = [[VVFramebufferView alloc] initWithFrame:CGRectZero];
    [_scroll addSubview:_screen];
    [self installGestures];

    _spinner = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleWhiteLarge];
    _spinner.center = CGPointMake(CGRectGetMidX(bounds), CGRectGetMidY(bounds) - 30);
    _spinner.autoresizingMask = UIViewAutoresizingFlexibleTopMargin | UIViewAutoresizingFlexibleBottomMargin
                              | UIViewAutoresizingFlexibleLeftMargin | UIViewAutoresizingFlexibleRightMargin;
    _spinner.hidesWhenStopped = YES;
    [self.view addSubview:_spinner];
    _status = [[UILabel alloc] initWithFrame:CGRectMake(10, CGRectGetMidY(bounds), bounds.size.width - 20, 40)];
    _status.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleTopMargin
                             | UIViewAutoresizingFlexibleBottomMargin;
    _status.backgroundColor = [UIColor clearColor];
    _status.textColor = [UIColor lightGrayColor];
    _status.textAlignment = NSTextAlignmentCenter;
    _status.numberOfLines = 2;
    [self.view addSubview:_status];

    _keyboard = [[VVKeyboardView alloc] initWithFrame:CGRectMake(-10, -10, 1, 1)];
    _keyboard.delegate = self;
    [self.view addSubview:_keyboard];

    _toolbar = [[UIToolbar alloc] initWithFrame:CGRectMake(0, bounds.size.height - VV_TOOLBAR_H,
                                                           bounds.size.width, VV_TOOLBAR_H)];
    _toolbar.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleTopMargin;
    _toolbar.barStyle = UIBarStyleBlack;
    _toolbar.translucent = YES;
    _toolbar.hidden = YES;

    [self.view addSubview:_toolbar];
    [self buildToolbar];

    _handle = [UIButton buttonWithType:UIButtonTypeCustom];
    _handle.frame = CGRectMake(0, 0, VV_HANDLE_W, VV_HANDLE_H);
    CALayer *grip = [CALayer layer];
    grip.frame = CGRectMake(VV_HANDLE_W - 14, 6, 20, VV_HANDLE_H - 12);    // half outside the edge
    grip.cornerRadius = 7;
    grip.backgroundColor = [UIColor colorWithWhite:1 alpha:0.3].CGColor;
    grip.borderColor = [UIColor colorWithWhite:0 alpha:0.4].CGColor;
    grip.borderWidth = 1;
    [_handle.layer addSublayer:grip];
    _handle.accessibilityLabel = L(@"tb.show");
    [_handle addTarget:self action:@selector(showToolbar) forControlEvents:UIControlEventTouchUpInside];
    _handle.hidden = YES;
    [self.view addSubview:_handle];

    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    [nc addObserver:self selector:@selector(keyboardWillChange:) name:UIKeyboardWillShowNotification object:nil];
    [nc addObserver:self selector:@selector(keyboardWillHide:) name:UIKeyboardWillHideNotification object:nil];
    [nc addObserver:self selector:@selector(didEnterBackground) name:UIApplicationDidEnterBackgroundNotification object:nil];
    [nc addObserver:self selector:@selector(willEnterForeground) name:UIApplicationWillEnterForegroundNotification object:nil];
    [nc addObserver:self selector:@selector(willTerminate) name:UIApplicationWillTerminateNotification object:nil];

    [self connect];
}

- (void)viewWillAppear:(BOOL)animated
{
    [super viewWillAppear:animated];
    if (_session.connected) [self setFullScreen:YES];
}

- (void)viewWillDisappear:(BOOL)animated
{
    [super viewWillDisappear:animated];
    [_keyboard resignFirstResponder];
    [self cancelDrag];
    if (![self isMovingFromParentViewController]) return;   // help is being shown
    [self hideInfo];
    [self dropPasswordAlert];
    [self stopAutohide];
    [_session stop];
    [UIApplication sharedApplication].idleTimerDisabled = NO;
    [self setFullScreen:NO];
}

- (void)setFullScreen:(BOOL)full
{
    if (full == _fullScreen) return;
    _fullScreen = full;
    [[UIApplication sharedApplication] setStatusBarHidden:full withAnimation:UIStatusBarAnimationFade];
    // Toggling after the status bar makes iOS 6 lay the navigation bar out again.
    if (!full) [self.navigationController setNavigationBarHidden:YES animated:NO];
    [self.navigationController setNavigationBarHidden:full animated:NO];
}

- (void)didReceiveMemoryWarning
{
    [super didReceiveMemoryWarning];
    VVPurgeCaches();    // the framebuffer itself is never duplicated here
}

#pragma mark - connection

- (void)connect
{
    [self hideInfo];
    [_session stop];
    _session = [[VVSession alloc] initWithHost:_server.host port:_server.port
                                      password:_password options:[_server options]];
    _session.delegate = self;
    _screen.session = _session;
    _status.text = [NSString stringWithFormat:L(@"screen.connecting"), [_server address]];
    _status.hidden = NO;
    [_spinner startAnimating];
    [_session start];
}

- (void)disconnect
{
    [self.navigationController popViewControllerAnimated:YES];
}

- (void)didEnterBackground
{
    if (!_session) return;
    _suspended = YES;
    [self hideInfo];
    [_keyboard resignFirstResponder];
    [self cancelDrag];
    _heldButtons = 0;
    [_session stopAndWait];
}

- (void)willEnterForeground
{
    if (!_suspended) return;
    _suspended = NO;
    [self connect];
}

- (void)willTerminate
{
    [_session stopAndWait];
}

- (void)sessionDidConnect:(VVSession *)session
{
    [_spinner stopAnimating];
    _status.hidden = YES;
    BOOL direct = !_server.viewOnly && [_server usesDirectTouchForDesktopName:session.desktopName];
    if (direct && !_direct) _fitMode = YES;     // direct touch starts fitted, whatever the option says
    _direct = direct;
    [self applyInputMode];
    [self buildToolbar];
    [self setToolbarShown:YES];
    [self updateZoomLimits];
    [self zoomChanged];
    [UIApplication sharedApplication].idleTimerDisabled = YES;
    if (!self.presentedViewController) [self setFullScreen:YES];
    if (_passwordTyped && _savePassword && !VVKeychainSetPassword(_server.identifier, _password))
        VVAlert(L(@"keychain.failed"), nil);
    _passwordTyped = NO;
}

- (NSString *)messageForError:(vv_err)error detail:(NSString *)detail
{
    NSString *key = [NSString stringWithFormat:@"err.%d", (int)error];
    NSString *text = L(key);
    if ([text isEqualToString:key]) text = L(@"err.unknown");
    return [detail length] ? [NSString stringWithFormat:@"%@\n(%@)", text, detail] : text;
}

- (void)session:(VVSession *)session didFailWithError:(vv_err)error message:(NSString *)message
{
    [_spinner stopAnimating];
    [UIApplication sharedApplication].idleTimerDisabled = NO;
    [_keyboard resignFirstResponder];
    [self cancelDrag];
    [self stopAutohide];
    _handle.hidden = YES;
    [self hideInfo];
    [self dropPasswordAlert];
    if (self.presentedViewController) [self dismissViewControllerAnimated:NO completion:nil];

    if (error == VV_ERR_NEED_PASSWORD || error == VV_ERR_AUTH_FAILED) {
        _status.text = L(@"screen.needPassword");
        _status.hidden = NO;
        _toolbar.hidden = YES;
        [self setFullScreen:NO];
        [self askPassword:error == VV_ERR_AUTH_FAILED ? [self messageForError:error detail:message] : nil];
        return;
    }
    VVAlert(L(@"screen.disconnected"), [self messageForError:error detail:message]);
    [self.navigationController popViewControllerAnimated:YES];
}

#pragma mark - password

- (void)askPassword:(NSString *)message
{
    [self dropPasswordAlert];
    _passwordAlert = [[UIAlertView alloc] initWithTitle:L(@"password.title") message:message delegate:self
                                      cancelButtonTitle:L(@"cancel")
                                      otherButtonTitles:L(@"password.connect"), L(@"password.save"), nil];
    _passwordAlert.alertViewStyle = UIAlertViewStyleSecureTextInput;
    [_passwordAlert show];
}

// UIAlertView keeps an unretained delegate: never leave one behind.
- (void)dropPasswordAlert
{
    _passwordAlert.delegate = nil;
    [_passwordAlert dismissWithClickedButtonIndex:_passwordAlert.cancelButtonIndex animated:NO];
    _passwordAlert = nil;
}

- (void)alertView:(UIAlertView *)alert clickedButtonAtIndex:(NSInteger)index
{
    if (alert != _passwordAlert) return;
    _passwordAlert = nil;
    if (index == alert.cancelButtonIndex) {
        [self disconnect];
        return;
    }
    _password = [[alert textFieldAtIndex:0].text copy];
    _passwordTyped = YES;
    _savePassword = index == alert.firstOtherButtonIndex + 1;
    [self connect];
}

#pragma mark - session output

- (void)session:(VVSession *)session didResize:(CGSize)size
{
    CGFloat previous = _haveZoom ? _scroll.zoomScale : 1;   // kept across resizes and reconnects
    _scroll.minimumZoomScale = 1;
    _scroll.maximumZoomScale = 1;
    _scroll.zoomScale = 1;
    [_screen setDesktopSize:size];
    _scroll.contentSize = size;
    _cursor = CGPointMake(floor(size.width / 2), floor(size.height / 2));
    _haveZoom = YES;
    [self updateZoomLimits];
    if (!_fitMode)
        _scroll.zoomScale = MAX(_scroll.minimumZoomScale, MIN(previous, _scroll.maximumZoomScale));
    [self zoomChanged];
}

- (void)session:(VVSession *)session didUpdateRect:(CGRect)rect
{
    [_screen invalidateRect:rect];
}

- (void)sessionDidRingBell:(VVSession *)session
{
    AudioServicesPlayAlertSound(kSystemSoundID_Vibrate);
}

- (void)session:(VVSession *)session didReceiveCutText:(NSString *)text
{
    if ([[NSUserDefaults standardUserDefaults] boolForKey:VVPrefServerClipboard])
        [UIPasteboard generalPasteboard].string = text;
}

#pragma mark - zoom and layout

- (CGFloat)fitScale
{
    CGSize desktop = _session.framebufferSize;
    CGSize view = _scroll.bounds.size;
    view.height -= _keyboardHeight;
    if (desktop.width < 1 || desktop.height < 1 || view.width < 1 || view.height < 1) return 1;
    return MIN(view.width / desktop.width, view.height / desktop.height);
}

- (void)updateZoomLimits
{
    if (!_haveZoom) return;
    CGFloat fit = [self fitScale];
    _scroll.minimumZoomScale = MIN(fit, 1);
    _scroll.maximumZoomScale = MAX(VV_MAX_ZOOM, fit);
    if (_fitMode) _scroll.zoomScale = fit;
    else if (_scroll.zoomScale < _scroll.minimumZoomScale) _scroll.zoomScale = _scroll.minimumZoomScale;
    [self centerContent];
}

// Centre a desktop smaller than the visible area, above the keyboard.
- (void)centerContent
{
    CGSize view = _scroll.bounds.size;
    CGSize content = _screen.frame.size;
    CGFloat x = MAX(0, floor((view.width - content.width) / 2));
    CGFloat y = MAX(0, floor((view.height - _keyboardHeight - content.height) / 2));
    _scroll.contentInset = UIEdgeInsetsMake(y, x, y + _keyboardHeight, x);
    // With one finger taken by the remote, the user cannot nudge a misplaced picture back.
    if (_direct && !_scroll.zooming) {
        CGPoint offset = _scroll.contentOffset;
        if (content.width <= view.width) offset.x = -x;
        if (content.height <= view.height - _keyboardHeight) offset.y = -y;
        _scroll.contentOffset = offset;
    }
}

- (void)zoomChanged
{
    [self centerContent];
    [_screen setSharpPixels:_scroll.zoomScale >= 2];
    [self updateCursorView];
}

- (void)toggleZoom
{
    CGFloat fit = [self fitScale];
    _fitMode = fabs(_scroll.zoomScale - fit) > 0.01;
    CGFloat target = _fitMode ? fit : MAX(1, _scroll.minimumZoomScale);
    [_scroll setZoomScale:target animated:YES];
}

- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    if (!CGSizeEqualToSize(_laidOutSize, self.view.bounds.size)) {
        _laidOutSize = self.view.bounds.size;
        [self updateZoomLimits];
        [self zoomChanged];
    }
    [self placeToolbar];
}

- (void)placeToolbar
{
    CGRect b = self.view.bounds;
    _toolbar.frame = CGRectMake(0, b.size.height - _keyboardHeight - VV_TOOLBAR_H, b.size.width, VV_TOOLBAR_H);
    _handle.frame = CGRectMake(b.size.width - VV_HANDLE_W, floor((b.size.height - _keyboardHeight - VV_HANDLE_H) / 2),
                               VV_HANDLE_W, VV_HANDLE_H);
}

- (UIView *)viewForZoomingInScrollView:(UIScrollView *)s { return _screen; }

- (void)scrollViewDidZoom:(UIScrollView *)s
{
    [self centerContent];
    [self updateCursorView];
}

- (void)scrollViewDidEndZooming:(UIScrollView *)s withView:(UIView *)view atScale:(CGFloat)scale
{
    _fitMode = fabs(scale - [self fitScale]) < 0.01;
    [self zoomChanged];
}

#pragma mark - keyboard

- (void)toggleKeyboard
{
    if ([_keyboard isFirstResponder]) [_keyboard resignFirstResponder];
    else [_keyboard becomeFirstResponder];
    [self restartAutohide];
}

- (void)keyboardKey:(uint32_t)keysym down:(BOOL)down
{
    [_session key:keysym down:down];
}

- (void)setKeyboardHeight:(CGFloat)height
{
    _keyboardHeight = height;
    [self updateZoomLimits];
    [self placeToolbar];
}

- (void)keyboardWillChange:(NSNotification *)n
{
    CGRect end = [n.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
    CGRect local = [self.view convertRect:end fromView:nil];
    [self setKeyboardHeight:MAX(0, self.view.bounds.size.height - local.origin.y)];
}

- (void)keyboardWillHide:(NSNotification *)n
{
    [_keyboard releaseModifiers];
    [self setKeyboardHeight:0];
}

#pragma mark - toolbar

- (void)toggleTrackpad
{
    _trackpad = !_trackpad;
    _trackpadItem.style = _trackpad ? UIBarButtonItemStyleDone : UIBarButtonItemStylePlain;
    [self applyTrackpadMode];
}

- (void)sendClipboard
{
    NSString *s = [UIPasteboard generalPasteboard].string;
    if (![s length]) {
        VVAlert(L(@"clipboard.empty"), nil);
        return;
    }
    [_session sendCutText:s];
}

#pragma mark - connection information

// The toolbar button opens and closes it; a tap on it closes it.
- (void)showInfo
{
    if (_info) {
        [self hideInfo];
        return;
    }
    _info = [[UIView alloc] initWithFrame:CGRectZero];
    _info.backgroundColor = [UIColor colorWithWhite:0 alpha:0.65];
    _info.layer.cornerRadius = 8;
    [_info addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(hideInfo)]];
    _infoLabel = [[UILabel alloc] initWithFrame:CGRectZero];
    _infoLabel.backgroundColor = [UIColor clearColor];
    _infoLabel.textColor = [UIColor whiteColor];
    _infoLabel.font = [UIFont fontWithName:@"Courier-Bold" size:12];
    _infoLabel.numberOfLines = 0;
    [_info addSubview:_infoLabel];
    if (_direct) {
        _infoHelp = [UIButton buttonWithType:UIButtonTypeRoundedRect];
        [_infoHelp setTitle:L(@"help") forState:UIControlStateNormal];
        [_infoHelp addTarget:self action:@selector(showHelp) forControlEvents:UIControlEventTouchUpInside];
        [_info addSubview:_infoHelp];
    }
    [self.view addSubview:_info];
    [self refreshInfo];
    _infoTimer = [NSTimer timerWithTimeInterval:1 target:self selector:@selector(refreshInfo) userInfo:nil repeats:YES];
    [[NSRunLoop mainRunLoop] addTimer:_infoTimer forMode:NSRunLoopCommonModes];
    [self restartAutohide];
}

// The timer retains the controller: every way out goes through here.
- (void)hideInfo
{
    [_infoTimer invalidate];
    _infoTimer = nil;
    [_info removeFromSuperview];
    _info = nil;
    _infoLabel = nil;
    _infoHelp = nil;
}

- (void)refreshInfo
{
    vv_stats stats;
    if (![_session getStats:&stats]) return;
    CGSize size = _session.framebufferSize;
    double bytes = (double)stats.bytes_in;
    NSString *received = bytes < 1024 * 1024 ? [NSString stringWithFormat:@"%.0f KB", bytes / 1024]
                                             : [NSString stringWithFormat:@"%.1f MB", bytes / (1024 * 1024)];
    NSString *mode = L(stats.continuous ? @"info.continuous" : @"info.pipelined");
    NSString *rtt = stats.rtt_samples
        ? [NSString stringWithFormat:L(@"info.rtt"), stats.rtt_us / 1000.0, stats.rtt_min_us / 1000.0,
                                     stats.rtt_avg_us / 1000.0]
        : L(@"info.noRtt");
    NSString *video = stats.h264 == VV_H264_HARDWARE ? [NSString stringWithFormat:L(@"info.h264Hardware"), stats.h264_ms]
        : stats.h264 == VV_H264_SOFTWARE ? [[NSString stringWithFormat:L(@"info.h264Software"), stats.h264_ms]
              stringByAppendingString:vv_h264_hardware_error()
                  ? [NSString stringWithFormat:L(@"info.h264HardwareError"), vv_h264_hardware_error()] : @""]
        : L(stats.h264 == VV_H264_OFFERED ? @"info.h264Offered" : @"info.h264Off");
    _infoLabel.text = [NSString stringWithFormat:L(@"info.text"), _session.desktopName ?: [_server displayName],
                       [_server address], (int)size.width, (int)size.height, mode, (double)stats.fps,
                       (double)stats.kbps, rtt, received, video];

    CGFloat max = self.view.bounds.size.width - 32;
    CGSize text = [_infoLabel sizeThatFits:CGSizeMake(max, CGFLOAT_MAX)];
    text = CGSizeMake(ceil(MIN(text.width, max)), ceil(text.height));
    // Never narrower than before, so that changing numbers do not make the box jitter.
    text.width = MAX(text.width, _infoLabel.frame.size.width);
    text.width = MIN(text.width, max);
    _infoLabel.frame = CGRectMake(8, 8, text.width, text.height);
    CGFloat height = text.height + 16;
    if (_infoHelp) {
        _infoHelp.frame = CGRectMake(8, height, text.width, 32);
        height += 40;
    }
    _info.frame = CGRectMake(8, 8, text.width + 16, height);
}

- (void)showHelp
{
    [self hideInfo];
    [_keyboard resignFirstResponder];
    [self cancelDrag];
    VVNavigationController *nav =
        [[VVNavigationController alloc] initWithRootViewController:[[VVHelpController alloc] init]];
    nav.modalPresentationStyle = UIModalPresentationFormSheet;
    [self presentViewController:nav animated:YES completion:nil];
}

@end
