#import <Cocoa/Cocoa.h>
#include "evihcra/core.hpp"
#include "evihcra/cli.hpp"
#include "evihcra/version.hpp"
#include <thread>
#include <optional>
#include <cmath>

using namespace evihcra;
static NSString *ns(const std::string &s) { return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @""; }
static std::string str(NSString *s) { return s.UTF8String ? s.UTF8String : ""; }

@interface EvihcraApp : NSObject <NSApplicationDelegate, NSWindowDelegate, NSTableViewDataSource, NSTableViewDelegate> {
    NSWindow *_window;
    NSTableView *_table;
    NSTextField *_output, *_target, *_status;
    NSSecureTextField *_password;
    NSPopUpButton *_format, *_codec, *_encryption, *_language, *_theme;
    NSButton *_maximum, *_preview, *_create, *_cancel;
    NSProgressIndicator *_progress;
    NSMutableDictionary<NSString *, NSControl *> *_labels;
    std::vector<fs::path> _inputs;
    std::string _lang;
    std::atomic_bool _cancelled;
    std::thread _worker;
    bool _busy, _closing;
}
@end

@implementation EvihcraApp
- (NSString *)t:(NSString *)key { return ns(text(str(key), _lang)); }
- (NSButton *)button:(NSString *)key action:(SEL)action {
    NSButton *b = [NSButton buttonWithTitle:[self t:key] target:self action:action];
    _labels[key] = b;
    return b;
}
- (NSTextField *)label:(NSString *)key {
    NSTextField *l = [NSTextField labelWithString:[self t:key]];
    _labels[key] = l;
    return l;
}
- (NSStackView *)row:(NSArray<NSView *> *)views {
    NSStackView *row = [NSStackView stackViewWithViews:views];
    row.orientation = NSUserInterfaceLayoutOrientationHorizontal;
    row.spacing = 8;
    row.alignment = NSLayoutAttributeCenterY;
    return row;
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    _labels = [NSMutableDictionary dictionary];
    _lang = str([[NSUserDefaults standardUserDefaults] stringForKey:@"language"] ?: @"zh");
    if (!supported_language(_lang)) _lang = "zh";
    _cancelled = false;
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 900, 610)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable | NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    _window.delegate = self;
    _window.minSize = NSMakeSize(800, 580);
    _window.releasedWhenClosed = NO;
    _output = [NSTextField textFieldWithString:@""];
    _target = [NSTextField textFieldWithString:@"300"];
    [_target.widthAnchor constraintEqualToConstant:90].active = YES;
    _password = [[NSSecureTextField alloc] initWithFrame:NSZeroRect];
    _password.placeholderString = [self t:@"password_not_saved"];
    _format = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_format addItemsWithTitles:@[@"zip", @"7z", @"gzip", @"zlib", @"xz", @"tar.gz", @"tar.xz", @"tar.zlib", @"docx", @"xlsx", @"pptx"]];
    _format.target = self; _format.action = @selector(formatChanged:);
    _codec = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_codec addItemsWithTitles:@[@"deflate", @"lzma2"]];
    _encryption = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    _encryption.target = self; _encryption.action = @selector(formatChanged:);
    _maximum = [NSButton checkboxWithTitle:[self t:@"maximum"] target:self action:@selector(formatChanged:)];
    _labels[@"maximum"] = _maximum;
    _language = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    for (const auto &l : languages()) [_language addItemWithTitle:ns(language_name(l))];
    [_language selectItemAtIndex:std::find(languages().begin(), languages().end(), _lang) - languages().begin()];
    _language.target = self; _language.action = @selector(languageChanged:);
    _theme = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    [_theme addItemsWithTitles:@[@"", @"", @""]];
    [_theme selectItemAtIndex:[[NSUserDefaults standardUserDefaults] integerForKey:@"theme"]];
    _theme.target = self; _theme.action = @selector(themeChanged:);
    NSStackView *toolbar = [self row:@[[self button:@"add_files" action:@selector(addFiles:)],
        [self button:@"add_folder" action:@selector(addFolder:)], [self button:@"remove_short" action:@selector(remove:)],
        [self button:@"clear" action:@selector(clear:)], _language, _theme,
        [self button:@"about" action:@selector(about:)]]];
    _table = [[NSTableView alloc] initWithFrame:NSZeroRect];
    for (NSString *key in @[@"file_name", @"location"]) {
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:key];
        column.width = [key isEqual:@"file_name"] ? 220 : 580;
        [_table addTableColumn:column];
    }
    _table.dataSource = self; _table.delegate = self;
    _table.allowsMultipleSelection = YES;
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    scroll.documentView = _table; scroll.hasVerticalScroller = YES; scroll.hasHorizontalScroller = YES;
    [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:170].active = YES;
    _preview = [self button:@"preview_short" action:@selector(preview:)];
    _create = [self button:@"create" action:@selector(create:)];
    _create.keyEquivalent = @"\r";
    _cancel = [self button:@"cancel" action:@selector(cancel:)];
    _cancel.keyEquivalent = @"\033";
    _status = [NSTextField wrappingLabelWithString:[self t:@"ready_short"]];
    [_status.heightAnchor constraintGreaterThanOrEqualToConstant:75].active = YES;
    _progress = [[NSProgressIndicator alloc] initWithFrame:NSZeroRect];
    _progress.style = NSProgressIndicatorStyleBar; _progress.indeterminate = YES;
    _progress.displayedWhenStopped = NO;
    NSStackView *root = [NSStackView stackViewWithViews:@[toolbar, scroll,
        [self row:@[[self label:@"format_short"], _format, [self label:@"codec_short"], _codec,
                     [self label:@"target_short"], _target, _maximum]],
        [self row:@[[self label:@"encryption_label"], _encryption, [self label:@"password_short"], _password]],
        [self row:@[[self label:@"destination"], _output, [self button:@"browse" action:@selector(browse:)]]],
        [self row:@[_preview, _create, _cancel, [self button:@"help_menu" action:@selector(help:)]]],
        _progress, _status]];
    root.orientation = NSUserInterfaceLayoutOrientationVertical;
    root.alignment = NSLayoutAttributeLeading; root.spacing = 12;
    root.translatesAutoresizingMaskIntoConstraints = NO;
    [_window.contentView addSubview:root];
    [NSLayoutConstraint activateConstraints:@[
        [root.leadingAnchor constraintEqualToAnchor:_window.contentView.leadingAnchor constant:14],
        [root.trailingAnchor constraintEqualToAnchor:_window.contentView.trailingAnchor constant:-14],
        [root.topAnchor constraintEqualToAnchor:_window.contentView.topAnchor constant:14],
        [root.bottomAnchor constraintEqualToAnchor:_window.contentView.bottomAnchor constant:-14]]];
    for (NSView *v in root.arrangedSubviews) [v.widthAnchor constraintEqualToAnchor:root.widthAnchor].active = YES;
    [_output setContentHuggingPriority:100 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [_password setContentHuggingPriority:100 forOrientation:NSLayoutConstraintOrientationHorizontal];
    [self languageChanged:nil]; [self themeChanged:nil]; [self formatChanged:_format];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:@"Evihcra"];
    NSMenuItem *appMenu = [[NSMenuItem alloc] initWithTitle:@"Evihcra" action:nil keyEquivalent:@""];
    NSMenu *submenu = [[NSMenu alloc] initWithTitle:@"Evihcra"];
    [submenu addItemWithTitle:[self t:@"close"] action:@selector(terminate:) keyEquivalent:@"q"];
    appMenu.submenu = submenu; [menu addItem:appMenu]; NSApp.mainMenu = menu;
    NSImage *icon = [[NSImage alloc] initWithContentsOfFile:[[NSBundle mainBundle] pathForResource:@"icon" ofType:@"png"]];
    if (icon) NSApp.applicationIconImage = icon;
    [_window center]; [_window makeKeyAndOrderFront:nil]; [NSApp activateIgnoringOtherApps:YES];
}
- (void)languageChanged:(id)sender {
    (void)sender;
    _lang = languages().at(_language.indexOfSelectedItem);
    [[NSUserDefaults standardUserDefaults] setObject:ns(_lang) forKey:@"language"];
    for (NSString *key in _labels) {
        NSControl *control = _labels[key];
        if ([control isKindOfClass:[NSButton class]]) ((NSButton *)control).title = [self t:key];
        else ((NSTextField *)control).stringValue = [self t:key];
    }
    _window.title = [NSString stringWithFormat:@"%@ %s", [self t:@"app"], EVIHCRA_VERSION];
    _password.placeholderString = [self t:@"password_not_saved"];
    for (NSTableColumn *column in _table.tableColumns) column.title = [self t:column.identifier];
    NSArray *themes = @[@"system", @"light", @"dark"];
    for (NSUInteger i = 0; i < 3; ++i) [_theme itemAtIndex:i].title = [self t:themes[i]];
    _window.contentView.userInterfaceLayoutDirection = _lang == "ar" ? NSUserInterfaceLayoutDirectionRightToLeft : NSUserInterfaceLayoutDirectionLeftToRight;
    _status.stringValue = [self t:@"ready_short"];
}
- (void)themeChanged:(id)sender {
    (void)sender;
    NSInteger index = _theme.indexOfSelectedItem;
    _window.appearance = index == 0 ? nil : [NSAppearance appearanceNamed:index == 1 ? NSAppearanceNameAqua : NSAppearanceNameDarkAqua];
    [[NSUserDefaults standardUserDefaults] setInteger:index forKey:@"theme"];
}
- (void)formatChanged:(id)sender {
    NSString *format = _format.titleOfSelectedItem;
    if (sender == _format) {
        [_encryption removeAllItems];
        [_encryption addItemWithTitle:@"none"];
        if ([format isEqual:@"zip"] || [format isEqual:@"7z"]) [_encryption addItemWithTitle:@"aes256"];
        if ([format isEqual:@"zip"]) [_encryption addItemWithTitle:@"zipcrypto"];
        _password.stringValue = @"";
    }
    _codec.enabled = !_busy && [format isEqual:@"7z"];
    _password.enabled = !_busy && ![_encryption.titleOfSelectedItem isEqual:@"none"];
    _target.enabled = !_busy && _maximum.state != NSControlStateValueOn;
    _preview.enabled = _create.enabled = !_busy && !_inputs.empty();
    _cancel.enabled = _busy;
}
- (void)add:(BOOL)folders {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = folders; panel.canChooseFiles = !folders; panel.allowsMultipleSelection = YES;
    if ([panel runModal] == NSModalResponseOK) {
        for (NSURL *url in panel.URLs) _inputs.push_back(fs::u8path(str(url.path)));
        [_table reloadData]; [self formatChanged:nil];
    }
}
- (void)addFiles:(id)sender { (void)sender; [self add:NO]; }
- (void)addFolder:(id)sender { (void)sender; [self add:YES]; }
- (void)clear:(id)sender { (void)sender; _inputs.clear(); [_table reloadData]; [self formatChanged:nil]; }
- (void)remove:(id)sender {
    (void)sender;
    NSIndexSet *selection = _table.selectedRowIndexes;
    for (NSInteger i = static_cast<NSInteger>(_inputs.size()) - 1; i >= 0; --i)
        if ([selection containsIndex:i]) _inputs.erase(_inputs.begin() + i);
    [_table reloadData]; [self formatChanged:nil];
}
- (NSInteger)numberOfRowsInTableView:(NSTableView *)table { (void)table; return _inputs.size(); }
- (NSView *)tableView:(NSTableView *)table viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)table;
    auto path = _inputs.at(row);
    return [NSTextField labelWithString:ns(utf8([column.identifier isEqual:@"file_name"] ? path.filename() : path.parent_path()))];
}
- (void)browse:(id)sender {
    (void)sender;
    NSSavePanel *panel = [NSSavePanel savePanel];
    panel.nameFieldStringValue = [@"archive." stringByAppendingString:_format.titleOfSelectedItem];
    if ([panel runModal] == NSModalResponseOK) _output.stringValue = panel.URL.path;
}
- (void)setBusy:(BOOL)busy {
    _busy = busy;
    for (NSString *key in _labels) _labels[key].enabled = !busy;
    for (NSControl *c in @[_output, _format, _codec, _encryption, _password, _target, _maximum, _language, _theme]) c.enabled = !busy;
    _table.enabled = !busy;
    [self formatChanged:nil];
    if (busy) [_progress startAnimation:nil]; else [_progress stopAnimation:nil];
}
- (void)run:(BOOL)write {
    if (_busy) return;
    Options options;
    options.inputs = _inputs; options.output = fs::u8path(str(_output.stringValue));
    options.format = str(_format.titleOfSelectedItem);
    options.codec = options.format == "7z" ? str(_codec.titleOfSelectedItem) : "deflate";
    options.encryption = str(_encryption.titleOfSelectedItem);
    options.password = str(_password.stringValue);
    options.maximize = _maximum.state == NSControlStateValueOn;
    try {
        auto value = str(_target.stringValue);
        std::size_t used = 0; options.target = std::stod(value, &used);
        if (used != value.size() || !std::isfinite(options.target)) throw Error("number");
    } catch (...) { _status.stringValue = [self t:@"number"]; return; }
    _cancelled = false;
    if (_worker.joinable()) _worker.join();
    [self setBusy:YES]; _status.stringValue = [self t:@"working"];
    _worker = std::thread([self, options = std::move(options), write]() mutable {
        @autoreleasepool {
            std::string message;
            try {
                Control control{&self->_cancelled, {}};
                auto p = write ? create_archive(options, control) : plan_archive(options, control);
                message = text(write ? "done" : "planned", self->_lang) + "\n" +
                          text("original_short", self->_lang) + ": " + std::to_string(p.source_size) + " B   " +
                          text("archive_size", self->_lang) + ": " + std::to_string(p.archive_size) + " B\n" +
                          (p.source_size ? text("actual_ratio", self->_lang) + ": " + std::to_string(p.ratio) + "%" : text("undefined_ratio", self->_lang));
            } catch (const Error &e) { message = text(e.key, self->_lang); }
              catch (...) { message = text("filesystem", self->_lang); }
            std::fill(options.password.begin(), options.password.end(), '\0');
            NSString *status = ns(message);
            dispatch_async(dispatch_get_main_queue(), ^{
                self->_password.stringValue = @"";
                self->_status.stringValue = status;
                [self setBusy:NO];
                if (self->_closing) [self->_window close];
            });
        }
    });
}
- (void)preview:(id)sender { (void)sender; [self run:NO]; }
- (void)create:(id)sender { (void)sender; [self run:YES]; }
- (void)cancel:(id)sender { (void)sender; _cancelled = true; _status.stringValue = [self t:@"cancel_pending"]; }
- (void)help:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init]; alert.messageText = [self t:@"help_menu"];
    alert.informativeText = [self t:@"ui_help"]; [alert runModal];
}
- (void)about:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = [NSString stringWithFormat:@"Evihcra %s", EVIHCRA_VERSION];
    alert.informativeText = @"Henglie / EternalBlaze\nhttps://github.com/Henglie/Evihcra";
    [alert addButtonWithTitle:[self t:@"close"]]; [alert addButtonWithTitle:[self t:@"donate"]];
    if ([alert runModal] == NSAlertSecondButtonReturn) {
        NSImage *image = [[NSImage alloc] initWithContentsOfFile:[[NSBundle mainBundle] pathForResource:@"contribution" ofType:@"jpg"]];
        NSAlert *support = [[NSAlert alloc] init]; support.messageText = [self t:@"donate_title"];
        NSImageView *view = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 0, 320, 320)];
        view.image = image; view.imageScaling = NSImageScaleProportionallyUpOrDown;
        support.accessoryView = view; support.informativeText = [self t:@"donate_hint"]; [support runModal];
    }
}
- (BOOL)windowShouldClose:(NSWindow *)window {
    (void)window;
    if (_busy) { _closing = true; _cancelled = true; return NO; }
    return YES;
}
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { (void)app; return YES; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    (void)app;
    if (_busy) { _closing = true; _cancelled = true; return NSTerminateCancel; }
    if (_worker.joinable()) _worker.join();
    return NSTerminateNow;
}
@end

int main(int argc, char **argv) {
    if (argc > 1) {
        std::string command = argv[1];
        if (command == "create" || command == "plan" || command == "formats" || command == "help" || command[0] == '-')
            return run_cli({argv, argv + argc});
    }
    @autoreleasepool {
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        EvihcraApp *delegate = [[EvihcraApp alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
