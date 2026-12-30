// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVServerEditController.h"
#import "VVKeychain.h"
#import "VVServer.h"

enum { FieldName, FieldHost, FieldPort, FieldPassword, FieldCount };

@interface VVServerEditController () <UITextFieldDelegate>
@end

@implementation VVServerEditController {
    VVServer *_server;
    NSArray *_fieldCells;
    NSArray *_optionCells;
    UITextField *_fields[FieldCount];
    UISwitch *_viewOnly;
    UISwitch *_fit;
    UISegmentedControl *_quality;
    UISegmentedControl *_touch;
    UITableViewCell *_touchCell;
    UISegmentedControl *_h264;
    UITableViewCell *_h264Cell;
}

- (id)initWithServer:(VVServer *)server
{
    if ((self = [super initWithStyle:UITableViewStyleGrouped])) {
        _server = server;
        self.title = L(server ? @"edit.title" : @"edit.newTitle");
    }
    return self;
}

- (UITableViewCell *)cellWithField:(int)i label:(NSString *)label placeholder:(NSString *)placeholder
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    cell.textLabel.text = label;
    cell.textLabel.font = [UIFont boldSystemFontOfSize:15];

    CGFloat w = cell.contentView.bounds.size.width;
    UITextField *f = [[UITextField alloc] initWithFrame:CGRectMake(110, 0, w - 118, cell.contentView.bounds.size.height)];
    f.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    f.contentVerticalAlignment = UIControlContentVerticalAlignmentCenter;
    f.placeholder = placeholder;
    f.delegate = self;
    f.returnKeyType = i == FieldPassword ? UIReturnKeyDone : UIReturnKeyNext;
    f.autocorrectionType = UITextAutocorrectionTypeNo;
    f.autocapitalizationType = i == FieldName ? UITextAutocapitalizationTypeWords : UITextAutocapitalizationTypeNone;
    f.clearButtonMode = UITextFieldViewModeWhileEditing;
    if (i == FieldHost) f.keyboardType = UIKeyboardTypeURL;
    if (i == FieldPort) f.keyboardType = UIKeyboardTypeNumberPad;
    if (i == FieldPassword) f.secureTextEntry = YES;
    [cell.contentView addSubview:f];
    _fields[i] = f;
    return cell;
}

- (UITableViewCell *)cellWithSwitch:(UISwitch *)sw label:(NSString *)label
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    cell.textLabel.text = label;
    cell.textLabel.font = [UIFont boldSystemFontOfSize:15];
    cell.accessoryView = sw;
    return cell;
}

- (UITableViewCell *)cellWithSegments:(UISegmentedControl *)segments
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    segments.frame = CGRectInset(cell.contentView.bounds, 8, 6);
    segments.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [cell.contentView addSubview:segments];
    return cell;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    _fieldCells = @[ [self cellWithField:FieldName label:L(@"edit.name") placeholder:L(@"edit.optional")],
                     [self cellWithField:FieldHost label:L(@"edit.host") placeholder:L(@"edit.hostHint")],
                     [self cellWithField:FieldPort label:L(@"edit.port") placeholder:@"5900"],
                     [self cellWithField:FieldPassword label:L(@"edit.password") placeholder:L(@"edit.optional")] ];

    _viewOnly = [[UISwitch alloc] initWithFrame:CGRectZero];
    _fit = [[UISwitch alloc] initWithFrame:CGRectZero];
    _quality = [[UISegmentedControl alloc] initWithItems:@[ L(@"quality.auto"), L(@"quality.high"),
                                                            L(@"quality.medium"), L(@"quality.low") ]];
    UITableViewCell *q = [self cellWithSegments:_quality];
    _touch = [[UISegmentedControl alloc] initWithItems:@[ L(@"touch.auto"), L(@"touch.desktop"), L(@"touch.direct") ]];
    _touchCell = [self cellWithSegments:_touch];
    _h264 = [[UISegmentedControl alloc] initWithItems:@[ L(@"h264.auto"), L(@"h264.off") ]];
    _h264Cell = [self cellWithSegments:_h264];
    _optionCells = @[ [self cellWithSwitch:_viewOnly label:L(@"edit.viewOnly")],
                      [self cellWithSwitch:_fit label:L(@"edit.fit")], q ];

    VVServer *s = _server ?: [[VVServer alloc] init];
    _fields[FieldName].text = s.name;
    _fields[FieldHost].text = s.host;
    _fields[FieldPort].text = [NSString stringWithFormat:@"%d", s.port];
    _fields[FieldPassword].text = _server ? VVKeychainPassword(s.identifier) : nil;
    _viewOnly.on = s.viewOnly;
    _fit.on = s.scaleToFit;
    _quality.selectedSegmentIndex = s.quality;
    _touch.selectedSegmentIndex = s.touchMode;
    _h264.selectedSegmentIndex = s.h264;

    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemSave target:self action:@selector(save)];
}

- (void)save
{
    NSString *portText = _fields[FieldPort].text;
    int port = [portText length] ? [portText intValue] : 5900;
    NSString *host = [VVServer hostFromInput:_fields[FieldHost].text ?: @"" port:&port];
    if (!host || port < 1 || port > 65535) {
        VVAlert(L(@"edit.invalidTitle"), L(@"edit.invalid"));
        return;
    }
    VVServer *s = _server ?: [[VVServer alloc] init];
    s.name = _fields[FieldName].text ?: @"";
    s.host = host;
    s.port = port;
    s.viewOnly = _viewOnly.on;
    s.scaleToFit = _fit.on;
    s.quality = _quality.selectedSegmentIndex;
    s.touchMode = _touch.selectedSegmentIndex;
    s.h264 = _h264.selectedSegmentIndex;
    if (!VVKeychainSetPassword(s.identifier, _fields[FieldPassword].text))
        VVAlert(L(@"keychain.failed"), nil);
    if (self.onSave) self.onSave(s);
    [self.navigationController popViewControllerAnimated:YES];
}

- (BOOL)textFieldShouldReturn:(UITextField *)field
{
    for (int i = 0; i < FieldCount - 1; i++)
        if (field == _fields[i]) {
            [_fields[i + 1] becomeFirstResponder];
            return NO;
        }
    [field resignFirstResponder];
    return NO;
}

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return 4; }

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)s
{
    return s == 0 ? [_fieldCells count] : s == 2 ? [_optionCells count] : 1;
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    switch (ip.section) {
        case 0:  return _fieldCells[ip.row];
        case 1:  return _touchCell;
        case 2:  return _optionCells[ip.row];
        default: return _h264Cell;
    }
}

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)s
{
    return L(s == 0 ? @"edit.sectionServer" : s == 1 ? @"edit.sectionTouch"
             : s == 2 ? @"edit.sectionOptions" : @"edit.sectionH264");
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)s
{
    return L(s == 0 ? @"security.warning" : s == 1 ? @"edit.touchFooter"
             : s == 2 ? @"edit.qualityFooter" : @"edit.h264Footer");
}

@end
