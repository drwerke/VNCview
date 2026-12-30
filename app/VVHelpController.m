// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVHelpController.h"

@implementation VVHelpController {
    NSArray *_sections;   // arrays of localization keys; section 0 is the option switch
}

- (id)init
{
    if ((self = [super initWithStyle:UITableViewStyleGrouped])) {
        self.title = L(@"help");
        _sections = @[ @[ @"help.clipboardOption" ],
                       @[ @"help.tap", @"help.twoTap", @"help.longPress", @"help.twoPan", @"help.onePan",
                          @"help.pinch", @"help.doubleTap", @"help.threeTap", @"help.trackpad" ],
                       @[ @"help.directIntro", @"help.directTouch", @"help.directZoom", @"help.directFit",
                          @"help.directButtons", @"help.directToolbar" ],
                       @[ @"help.keyboard", @"help.modifiers", @"help.clipboard" ],
                       @[ @"security.warning" ] ];
    }
    return self;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    // Presented modally from the remote screen: it needs its own way out.
    if ([self.navigationController.viewControllers count] && self.navigationController.viewControllers[0] == self)
        self.navigationItem.rightBarButtonItem =
            [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(done)];
}

- (void)done { [self dismissViewControllerAnimated:YES completion:nil]; }

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return [_sections count]; }

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)s { return [_sections[s] count]; }

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)s
{
    NSArray *keys = @[ @"help.sectionOptions", @"help.sectionGestures", @"help.sectionDirect",
                       @"help.sectionKeyboard", @"help.sectionSecurity" ];
    return L(keys[s]);
}

- (CGFloat)tableView:(UITableView *)tv heightForRowAtIndexPath:(NSIndexPath *)ip
{
    if (ip.section == 0) return 44;
    CGFloat width = tv.bounds.size.width - (VVPad() ? 130 : 40);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // iOS 6 text measuring
    CGSize size = [L(_sections[ip.section][ip.row]) sizeWithFont:[UIFont systemFontOfSize:14]
                                               constrainedToSize:CGSizeMake(width, 2000)
                                                   lineBreakMode:NSLineBreakByWordWrapping];
#pragma clang diagnostic pop
    return MAX(44, ceil(size.height) + 20);
}

- (void)willAnimateRotationToInterfaceOrientation:(UIInterfaceOrientation)o duration:(NSTimeInterval)d
{
    [super willAnimateRotationToInterfaceOrientation:o duration:d];
    [self.tableView reloadData];
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    cell.textLabel.text = L(_sections[ip.section][ip.row]);
    cell.textLabel.font = [UIFont systemFontOfSize:14];
    cell.textLabel.numberOfLines = 0;
    if (ip.section == 0) {
        UISwitch *sw = [[UISwitch alloc] initWithFrame:CGRectZero];
        sw.on = [[NSUserDefaults standardUserDefaults] boolForKey:VVPrefServerClipboard];
        [sw addTarget:self action:@selector(toggleClipboard:) forControlEvents:UIControlEventValueChanged];
        cell.accessoryView = sw;
    }
    return cell;
}

- (void)toggleClipboard:(UISwitch *)sw
{
    [[NSUserDefaults standardUserDefaults] setBool:sw.on forKey:VVPrefServerClipboard];
}

@end
