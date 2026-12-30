// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVServerListController.h"
#import "VVServerEditController.h"
#import "VVScreenController.h"
#import "VVHelpController.h"
#import "VVKeychain.h"
#import "VVServer.h"

@implementation VVServerListController {
    NSMutableArray *_servers;
}

- (id)init
{
    if ((self = [super initWithStyle:UITableViewStylePlain])) self.title = @"VNCview";
    return self;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    _servers = [VVServer loadAll];
    self.tableView.rowHeight = 56;
    self.tableView.allowsSelectionDuringEditing = YES;
    self.tableView.tableFooterView = [[UIView alloc] initWithFrame:CGRectZero];
    UIBarButtonItem *help = [[UIBarButtonItem alloc] initWithImage:VVIcon(@"help") style:UIBarButtonItemStyleBordered
                                                            target:self action:@selector(showHelp)];
    help.accessibilityLabel = L(@"help");
    self.navigationItem.leftBarButtonItems = @[ self.editButtonItem, help ];
    self.navigationItem.rightBarButtonItem =
        [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemAdd target:self action:@selector(addServer)];
}

- (void)viewWillAppear:(BOOL)animated
{
    [super viewWillAppear:animated];
    [self.tableView reloadData];
}

- (void)showHelp
{
    VVHelpController *help = [[VVHelpController alloc] init];
    [self.navigationController pushViewController:help animated:YES];
}

- (void)addServer { [self edit:nil]; }

- (void)edit:(VVServer *)server
{
    VVServerEditController *e = [[VVServerEditController alloc] initWithServer:server];
    __weak VVServerListController *weakSelf = self;
    e.onSave = ^(VVServer *saved) { [weakSelf store:saved]; };
    [self.navigationController pushViewController:e animated:YES];
}

- (void)store:(VVServer *)server
{
    if (![_servers containsObject:server]) [_servers addObject:server];
    [VVServer saveAll:_servers];
    [self.tableView reloadData];
}

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)section
{
    return [_servers count];
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)section
{
    return [_servers count] ? nil : L(@"list.empty");
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *cell = [tv dequeueReusableCellWithIdentifier:@"server"];
    if (!cell) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:@"server"];
        cell.accessoryType = UITableViewCellAccessoryDetailDisclosureButton;
        cell.editingAccessoryType = UITableViewCellAccessoryDisclosureIndicator;
    }
    VVServer *s = _servers[ip.row];
    cell.textLabel.text = [s displayName];
    cell.detailTextLabel.text = s.viewOnly
        ? [NSString stringWithFormat:@"%@ — %@", [s address], L(@"edit.viewOnly")] : [s address];
    return cell;
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    [tv deselectRowAtIndexPath:ip animated:YES];
    VVServer *s = _servers[ip.row];
    if (tv.editing) {
        [self edit:s];
    } else {
        VVScreenController *screen = [[VVScreenController alloc] initWithServer:s];
        [self.navigationController pushViewController:screen animated:YES];
    }
}

- (void)tableView:(UITableView *)tv accessoryButtonTappedForRowWithIndexPath:(NSIndexPath *)ip
{
    [self edit:_servers[ip.row]];
}

- (void)tableView:(UITableView *)tv commitEditingStyle:(UITableViewCellEditingStyle)style
                                     forRowAtIndexPath:(NSIndexPath *)ip
{
    if (style != UITableViewCellEditingStyleDelete) return;
    VVServer *s = _servers[ip.row];
    VVKeychainSetPassword(s.identifier, nil);
    [_servers removeObjectAtIndex:ip.row];
    [VVServer saveAll:_servers];
    [tv deleteRowsAtIndexPaths:@[ ip ] withRowAnimation:UITableViewRowAnimationAutomatic];
    if (![_servers count]) [tv reloadData];
}

- (BOOL)tableView:(UITableView *)tv canMoveRowAtIndexPath:(NSIndexPath *)ip { return YES; }

- (void)tableView:(UITableView *)tv moveRowAtIndexPath:(NSIndexPath *)from toIndexPath:(NSIndexPath *)to
{
    VVServer *s = _servers[from.row];
    [_servers removeObjectAtIndex:from.row];
    [_servers insertObject:s atIndex:to.row];
    [VVServer saveAll:_servers];
}

@end
