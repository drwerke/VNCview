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
    UITableViewCell *q = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    q.selectionStyle = UITableViewCellSelectionStyleNone;
    _quality.frame = CGRectInset(q.contentView.bounds, 8, 6);
    _quality.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    [q.contentView addSubview:_quality];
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

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return 2; }

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)s
{
    return s == 0 ? [_fieldCells count] : [_optionCells count];
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    return ip.section == 0 ? _fieldCells[ip.row] : _optionCells[ip.row];
}

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)s
{
    return L(s == 0 ? @"edit.sectionServer" : @"edit.sectionOptions");
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)s
{
    return s == 0 ? L(@"security.warning") : L(@"edit.qualityFooter");
}

@end
