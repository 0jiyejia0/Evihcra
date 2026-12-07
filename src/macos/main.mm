#import <AppKit/AppKit.h>
#import <dispatch/dispatch.h>

#include "evihcra/cli.hpp"
#include "evihcra/core.hpp"
#include "evihcra/version.hpp"
#include <algorithm>
#include <cmath>
#include <memory>

namespace {
NSString *string(const std::string &value) {
    NSString *decoded = [[NSString alloc] initWithBytes:value.data()
                                                 length:value.size()
                                               encoding:NSUTF8StringEncoding];
    return decoded ? decoded : @"";
}

NSString *localized(const std::string &language, const char *key) {
    return string(evihcra::text(key, language));
}

evihcra::fs::path path(NSURL *url) {
    return evihcra::fs::path(url.fileSystemRepresentation);
}

NSStackView *stack(NSArray<NSView *> *views, NSUserInterfaceLayoutOrientation orientation,
                   CGFloat spacing) {
    NSStackView *view = [NSStackView stackViewWithViews:views];
    view.orientation = orientation;
    view.distribution = NSStackViewDistributionFill;
    view.alignment = orientation == NSUserInterfaceLayoutOrientationVertical
                         ? NSLayoutAttributeLeading : NSLayoutAttributeCenterY;
    view.spacing = spacing;
    return view;
}

NSView *spacer() {
    NSView *view = [[NSView alloc] init];
    [view setContentHuggingPriority:NSLayoutPriorityDefaultLow - 1
                   forOrientation:NSLayoutConstraintOrientationHorizontal];
    return view;
}

void addOption(NSPopUpButton *popup, NSString *title, NSString *value) {
    [popup addItemWithTitle:title];
    popup.itemArray.lastObject.representedObject = value;
}

NSString *selection(NSPopUpButton *popup) {
    return popup.selectedItem.representedObject;
}

// Bloatli is the project's Brotli codec; only .br and .tar.br carry a level.
BOOL is_bloatli(NSString *format) {
    return [format isEqualToString:@"br"] || [format isEqualToString:@"tar.br"];
}

BOOL supports_mtime(NSString *format) {
    return ![format isEqualToString:@"zlib"] && ![format isEqualToString:@"xz"] &&
           ![format isEqualToString:@"bz2"] && ![format isEqualToString:@"br"];
}

NSString *archiveSize(std::uint64_t count) {
    return [NSByteCountFormatter stringFromByteCount:static_cast<long long>(count)
                                         countStyle:NSByteCountFormatterCountStyleFile];
}

struct Job {
    evihcra::Options options;
    std::atomic_bool cancelled{false};
    std::atomic<std::uint64_t> done{0}, total{0};
};
} // namespace

@interface EvihcraApp : NSObject <NSApplicationDelegate, NSWindowDelegate,
                                    NSTableViewDataSource, NSTableViewDelegate,
                                    NSTextFieldDelegate>
@end

@implementation EvihcraApp {
    NSWindow *_window;
    NSTableView *_table;
    NSMutableArray<NSURL *> *_inputs;
    NSURL *_directory;
    NSURL *_lastArchive;

    NSButton *_addFiles, *_addFolders, *_remove, *_clear;
    NSButton *_browse, *_maximize, *_reveal, *_preview, *_create, *_cancel;
    NSPopUpButton *_settings;
    NSMapTable<NSControl *, NSString *> *_labels;
    std::string _language;
    NSPopUpButton *_format, *_codec, *_level, *_encryption, *_mtime;
    NSTextField *_ratio, *_customTime, *_name, *_suffix, *_folder, *_fileCount, *_status, *_sizes;
    NSPopUpButton *_targetUnit;
    NSTextField *_targetNote;
    NSString *_savedRatio;
    NSString *_savedSize;
    BOOL _usingSize;
    NSGridRow *_customTimeRow;
    NSSecureTextField *_password;
    NSProgressIndicator *_progress;
    NSTimer *_timer;
    std::shared_ptr<Job> _job;
    BOOL _closeAfterJob, _quitAfterJob, _showingBloatli;
    NSControlStateValue _inactiveMaximum;
}

- (NSString *)tr:(const char *)key {
    return localized(_language, key);
}

- (NSButton *)button:(const char *)key action:(SEL)action {
    NSButton *button = [NSButton buttonWithTitle:[self tr:key] target:self action:action];
    [_labels setObject:@(key) forKey:button];
    return button;
}

- (NSTextField *)fieldLabel:(const char *)key heading:(BOOL)heading {
    NSTextField *field = [NSTextField labelWithString:[self tr:key]];
    if (heading)
        field.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
    [_labels setObject:@(key) forKey:field];
    return field;
}

- (NSPopUpButton *)popup {
    NSPopUpButton *popup = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:NO];
    popup.target = self;
    popup.action = @selector(optionsChanged:);
    return popup;
}

- (void)installMenu {
    NSMenu *menu = [[NSMenu alloc] init];
    NSMenuItem *application = [[NSMenuItem alloc] init];
    application.title = @"Evihcra";
    [menu addItem:application];
    NSMenu *applicationMenu = [[NSMenu alloc] initWithTitle:application.title];
    application.submenu = applicationMenu;
    NSMenuItem *about = [applicationMenu addItemWithTitle:[self tr:"about"]
                                                  action:@selector(about:) keyEquivalent:@""];
    about.target = self;
    [applicationMenu addItem:[NSMenuItem separatorItem]];
    NSString *quit = [[self tr:"quit"] stringByAppendingString:@" Evihcra"];
    [applicationMenu addItemWithTitle:quit action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenuItem *edit = [[NSMenuItem alloc] init];
    edit.title = [self tr:"edit"];
    [menu addItem:edit];
    NSMenu *editMenu = [[NSMenu alloc] initWithTitle:edit.title];
    edit.submenu = editMenu;
    [editMenu addItemWithTitle:[self tr:"cut"] action:@selector(cut:) keyEquivalent:@"x"];
    [editMenu addItemWithTitle:[self tr:"copy"] action:@selector(copy:) keyEquivalent:@"c"];
    [editMenu addItemWithTitle:[self tr:"paste"] action:@selector(paste:) keyEquivalent:@"v"];
    [editMenu addItemWithTitle:[self tr:"select_all"] action:@selector(selectAll:) keyEquivalent:@"a"];
    NSMenuItem *help = [[NSMenuItem alloc] init];
    help.title = [self tr:"help_menu"];
    [menu addItem:help];
    NSMenu *helpMenu = [[NSMenu alloc] initWithTitle:help.title];
    help.submenu = helpMenu;
    NSMenuItem *guide = [helpMenu addItemWithTitle:[self tr:"help_menu"]
                                           action:@selector(help:) keyEquivalent:@""];
    guide.target = self;
    NSApp.mainMenu = menu;
    NSApp.helpMenu = helpMenu;
}

- (void)updateSettingsMenu {
    NSMenu *menu = [[NSMenu alloc] init];
    menu.autoenablesItems = NO;
    [menu addItemWithTitle:[self tr:"settings"] action:nil keyEquivalent:@""];

    NSMenuItem *language = [menu addItemWithTitle:[self tr:"language"] action:nil keyEquivalent:@""];
    language.submenu = [[NSMenu alloc] initWithTitle:language.title];
    for (const auto &code : evihcra::languages()) {
        NSMenuItem *item = [language.submenu addItemWithTitle:string(evihcra::language_name(code))
                                                      action:@selector(changeLanguage:) keyEquivalent:@""];
        item.target = self;
        item.representedObject = string(code);
        item.state = code == _language ? NSControlStateValueOn : NSControlStateValueOff;
    }

    NSMenuItem *theme = [menu addItemWithTitle:[self tr:"theme_label"] action:nil keyEquivalent:@""];
    theme.submenu = [[NSMenu alloc] initWithTitle:theme.title];
    NSInteger activeTheme = [NSUserDefaults.standardUserDefaults integerForKey:@"theme"];
    NSInteger index = 0;
    for (const char *key : {"system", "light", "dark"}) {
        NSMenuItem *item = [theme.submenu addItemWithTitle:[self tr:key]
                                                   action:@selector(changeTheme:) keyEquivalent:@""];
        item.target = self;
        item.tag = index;
        item.state = index == activeTheme ? NSControlStateValueOn : NSControlStateValueOff;
        ++index;
    }
    _settings.menu = menu;
    [_settings selectItemAtIndex:0];
}

- (void)applyTheme {
    NSInteger theme = [NSUserDefaults.standardUserDefaults integerForKey:@"theme"];
    _window.appearance = theme == 1 ? [NSAppearance appearanceNamed:NSAppearanceNameAqua]
                       : theme == 2 ? [NSAppearance appearanceNamed:NSAppearanceNameDarkAqua] : nil;
}

- (void)changeTheme:(NSMenuItem *)sender {
    [NSUserDefaults.standardUserDefaults setInteger:sender.tag forKey:@"theme"];
    [self applyTheme];
    [self updateSettingsMenu];
}

- (void)updateLanguage {
    [_labels setObject:(_usingSize ? @"size_brief" : @"ratio_brief") forKey:_targetNote];
    for (NSControl *control in _labels) {
        NSString *title = [self tr:[_labels objectForKey:control].UTF8String];
        if ([control isKindOfClass:NSButton.class])
            ((NSButton *)control).title = title;
        else
            control.stringValue = title;
    }
    _window.title = [[self tr:"app"] stringByAppendingFormat:@"  %s", EVIHCRA_VERSION];
    _window.contentView.userInterfaceLayoutDirection =
        _language == "ar" ? NSUserInterfaceLayoutDirectionRightToLeft
                          : NSUserInterfaceLayoutDirectionLeftToRight;
    for (NSTableColumn *column in _table.tableColumns)
        column.title = [self tr:column.identifier.UTF8String];
    [_format setAccessibilityLabel:[self tr:"format_label"]];
    [_codec setAccessibilityLabel:[self tr:"codec_short"]];
    [_level setAccessibilityLabel:[self tr:"bloatli_level"]];
    [_encryption setAccessibilityLabel:[self tr:"encryption_label"]];
    [_mtime setAccessibilityLabel:[self tr:"mtime_short"]];
    [_customTime setAccessibilityLabel:[self tr:"mtime_custom_short"]];
    [_targetUnit setAccessibilityLabel:[self tr:"target_unit"]];
    [_ratio setAccessibilityLabel:[self tr:_usingSize ? "target_size_label" : "target_short"]];
    [_password setAccessibilityLabel:[self tr:"password_short"]];
    [_name setAccessibilityLabel:[self tr:"file_name"]];
    _password.placeholderString = [self tr:"password_not_saved"];
    _customTime.placeholderString = @"YYYY-MM-DD HH:MM:SS";
    NSString *previousMtime = selection(_mtime);
    [_mtime removeAllItems];
    addOption(_mtime, [self tr:"mtime_source"], @"source");
    addOption(_mtime, [self tr:"mtime_now"], @"now");
    addOption(_mtime, [self tr:"mtime_custom"], @"custom");
    addOption(_mtime, [self tr:"mtime_fixed"], @"fixed");
    NSInteger retainedMtime = previousMtime
        ? [_mtime.menu indexOfItemWithRepresentedObject:previousMtime] : 0;
    [_mtime selectItemAtIndex:retainedMtime < 0 ? 0 : retainedMtime];
    [self installMenu];
    [self updateSettingsMenu];
    [self optionsChanged:_format];
    [self updateFiles];
}

- (void)changeLanguage:(NSMenuItem *)sender {
    if (_job)
        return;
    NSString *code = sender.representedObject;
    _language = code.UTF8String;
    [NSUserDefaults.standardUserDefaults setObject:code forKey:@"language"];
    [self updateLanguage];
}

- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    (void)notification;
    _labels = [NSMapTable weakToStrongObjectsMapTable];
    _inputs = [[NSMutableArray alloc] init];
    _savedRatio = @"300";
    _savedSize = @"10";
    _usingSize = NO;
    NSString *savedLanguage = [NSUserDefaults.standardUserDefaults stringForKey:@"language"];
    NSString *systemLanguage = NSLocale.preferredLanguages.firstObject;
    NSString *preferred = savedLanguage ? savedLanguage : systemLanguage;
    _language = evihcra::language_from_locale(preferred ? preferred.UTF8String : "").c_str();
    if (!evihcra::supported_language(_language))
        _language = "en";

    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 960, 560)
                                         styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                   NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                           backing:NSBackingStoreBuffered defer:NO];
    _window.contentMinSize = NSMakeSize(880, 500);
    _window.delegate = self;
    _window.releasedWhenClosed = NO;
    [self buildContent];
    [self applyTheme];
    [self updateLanguage];
    [_window center];
    [_window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (NSStackView *)filePane {
    _table = [[NSTableView alloc] initWithFrame:NSZeroRect];
    _table.dataSource = self;
    _table.delegate = self;
    _table.allowsMultipleSelection = YES;
    _table.usesAlternatingRowBackgroundColors = YES;
    _table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    _table.autoresizingMask = NSViewWidthSizable;
    [_table registerForDraggedTypes:@[NSPasteboardTypeFileURL]];

    for (NSString *key in @[@"file_name", @"size", @"location"]) {
        NSTableColumn *column = [[NSTableColumn alloc] initWithIdentifier:key];
        column.width = [key isEqualToString:@"size"] ? 90 : 190;
        column.minWidth = [key isEqualToString:@"size"] ? 65 : 100;
        [_table addTableColumn:column];
    }

    NSScrollView *scroll = [[NSScrollView alloc] init];
    scroll.borderType = NSBezelBorder;
    scroll.hasVerticalScroller = YES;
    scroll.documentView = _table;
    [scroll setContentHuggingPriority:NSLayoutPriorityDefaultLow - 1
                     forOrientation:NSLayoutConstraintOrientationVertical];

    _fileCount = [NSTextField labelWithString:@""];
    _fileCount.textColor = NSColor.secondaryLabelColor;
    _fileCount.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];

    NSStackView *pane = stack(@[scroll, _fileCount], NSUserInterfaceLayoutOrientationVertical, 10);
    [NSLayoutConstraint activateConstraints:@[
        [scroll.widthAnchor constraintEqualToAnchor:pane.widthAnchor],
        [scroll.heightAnchor constraintGreaterThanOrEqualToConstant:165]
    ]];
    return pane;
}

- (NSStackView *)optionsPane {
    _format = [self popup];
    for (NSArray<NSString *> *format in @[@[@"ZIP", @"zip"], @[@"7z", @"7z"],
                                         @[@"gzip", @"gzip"], @[@"zlib", @"zlib"],
                                         @[@"XZ", @"xz"], @[@"tar.gz", @"tar.gz"],
                                         @[@"tar.xz", @"tar.xz"], @[@"tar.zlib", @"tar.zlib"],
                                         @[@"DOCX", @"docx"], @[@"XLSX", @"xlsx"],
                                         @[@"PPTX", @"pptx"], @[@"Bloatli (.br)", @"br"],
                                         @[@"TAR + Bloatli (.tar.br)", @"tar.br"]])
        addOption(_format, format[0], format[1]);
    [_format selectItemAtIndex:0];
    _codec = [self popup];
    addOption(_codec, @"DEFLATE", @"deflate");
    addOption(_codec, @"LZMA2", @"lzma2");
    // Shared level chooser for .br and .tar.br; the selection survives format changes.
    _inactiveMaximum = NSControlStateValueOn;
    _level = [self popup];
    for (NSInteger level = 0; level <= 11; ++level)
        addOption(_level, [@(level) stringValue], [@(level) stringValue]);
    [_level selectItemAtIndex:11];
    _encryption = [self popup];
    _mtime = [self popup];

    _ratio = [NSTextField textFieldWithString:_savedRatio];
    _ratio.delegate = self;
    _targetUnit = [self popup];
    for (NSString *unit in @[@"%", @"B", @"KiB", @"MiB", @"GiB", @"KB", @"MB", @"GB"])
        addOption(_targetUnit, unit, unit);
    [_targetUnit selectItemAtIndex:0];
    [_targetUnit setContentHuggingPriority:NSLayoutPriorityDefaultHigh
                           forOrientation:NSLayoutConstraintOrientationHorizontal];
    NSStackView *target = stack(@[_ratio, _targetUnit], NSUserInterfaceLayoutOrientationHorizontal, 6);
    // Keep the options rows and grid at their intrinsic height so extra window height stays below the pane.
    [target setContentHuggingPriority:NSLayoutPriorityDefaultHigh
                       forOrientation:NSLayoutConstraintOrientationVertical];
    [_targetUnit.widthAnchor constraintEqualToConstant:74].active = YES;
    _maximize = [NSButton checkboxWithTitle:[self tr:"maximum"] target:self action:@selector(optionsChanged:)];
    [_maximize setContentHuggingPriority:NSLayoutPriorityDefaultHigh
                          forOrientation:NSLayoutConstraintOrientationVertical];
    [_labels setObject:@"maximum" forKey:_maximize];
    _password = [[NSSecureTextField alloc] init];
    _password.delegate = self;
    _customTime = [NSTextField textFieldWithString:@""];
    _customTime.delegate = self;

    NSGridView *grid = [NSGridView gridViewWithViews:@[
        @[[self fieldLabel:"format_short" heading:NO], _format],
        @[[self fieldLabel:"codec_short" heading:NO], _codec],
        @[[self fieldLabel:"bloatli_level" heading:NO], _level],
        @[[self fieldLabel:"target_value" heading:NO], target],
        @[[NSTextField labelWithString:@""], _maximize],
        @[[self fieldLabel:"encryption_label" heading:NO], _encryption],
        @[[self fieldLabel:"password_short" heading:NO], _password],
        @[[self fieldLabel:"mtime_short" heading:NO], _mtime],
        @[[self fieldLabel:"mtime_custom_short" heading:NO], _customTime]
    ]];
    [grid setContentHuggingPriority:NSLayoutPriorityDefaultHigh
                     forOrientation:NSLayoutConstraintOrientationVertical];
    _customTimeRow = [grid rowAtIndex:grid.numberOfRows - 1];
    grid.rowSpacing = 10;
    grid.columnSpacing = 12;
    [grid columnAtIndex:1].xPlacement = NSGridCellPlacementFill;

    _targetNote = [self fieldLabel:"ratio_brief" heading:NO];
    _targetNote.textColor = NSColor.secondaryLabelColor;
    _targetNote.font = [NSFont systemFontOfSize:NSFont.smallSystemFontSize];
    _targetNote.maximumNumberOfLines = 0;
    _targetNote.lineBreakMode = NSLineBreakByWordWrapping;
    NSStackView *pane = stack(@[[self fieldLabel:"archive_options" heading:YES], grid, _targetNote],
                              NSUserInterfaceLayoutOrientationVertical, 14);
    [pane setContentHuggingPriority:NSLayoutPriorityDefaultHigh
                     forOrientation:NSLayoutConstraintOrientationVertical];
    [NSLayoutConstraint activateConstraints:@[
        [pane.widthAnchor constraintEqualToConstant:305],
        [grid.widthAnchor constraintEqualToAnchor:pane.widthAnchor],
        [_targetNote.widthAnchor constraintEqualToAnchor:pane.widthAnchor]
    ]];
    return pane;
}

- (void)buildContent {
    _addFiles = [self button:"add_files" action:@selector(addInputs:)];
    _addFiles.keyEquivalent = @"o";
    _addFiles.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    _addFolders = [self button:"add_folder" action:@selector(addInputs:)];
    _remove = [self button:"remove_short" action:@selector(removeInputs:)];
    _clear = [self button:"clear" action:@selector(clearInputs:)];
    _settings = [[NSPopUpButton alloc] initWithFrame:NSZeroRect pullsDown:YES];
    NSButton *about = [self button:"about" action:@selector(about:)];
    NSStackView *toolbar = stack(@[_addFiles, _addFolders, _remove, _clear, spacer(), _settings, about],
                                 NSUserInterfaceLayoutOrientationHorizontal, 8);

    NSStackView *files = [self filePane];
    NSStackView *body = stack(@[files, [self optionsPane]], NSUserInterfaceLayoutOrientationHorizontal, 26);
    body.alignment = NSLayoutAttributeTop;
    [files.heightAnchor constraintEqualToAnchor:body.heightAnchor].active = YES;

    _name = [NSTextField textFieldWithString:@"Archive"];
    _name.delegate = self;
    _suffix = [NSTextField labelWithString:@".zip"];
    _suffix.textColor = NSColor.secondaryLabelColor;
    _folder = [NSTextField labelWithString:@""];
    _folder.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [_folder setContentCompressionResistancePriority:NSLayoutPriorityDefaultLow
                                      forOrientation:NSLayoutConstraintOrientationHorizontal];
    _folder.textColor = NSColor.secondaryLabelColor;
    _browse = [self button:"browse" action:@selector(chooseFolder:)];
    NSStackView *output = stack(@[[self fieldLabel:"destination" heading:YES], _name, _suffix, _folder, _browse],
                                   NSUserInterfaceLayoutOrientationHorizontal, 8);
    [_name.widthAnchor constraintEqualToConstant:175].active = YES;

    _status = [NSTextField wrappingLabelWithString:@""];
    _status.selectable = YES;
    _sizes = [NSTextField wrappingLabelWithString:@""];
    _sizes.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightMedium];
    _sizes.selectable = YES;
    _progress = [[NSProgressIndicator alloc] init];
    _progress.style = NSProgressIndicatorStyleBar;
    _progress.controlSize = NSControlSizeSmall;
    _progress.maxValue = 1.0;

    _reveal = [self button:"open_folder" action:@selector(revealOutput:)];
    _preview = [self button:"preview_short" action:@selector(start:)];
    _create = [self button:"create" action:@selector(start:)];
    _cancel = [self button:"cancel" action:@selector(cancel:)];
    _cancel.keyEquivalent = @"\033";
    NSStackView *actions = stack(@[_reveal, spacer(), _cancel, _preview, _create],
                                 NSUserInterfaceLayoutOrientationHorizontal, 8);

    NSBox *separator = [[NSBox alloc] init];
    separator.boxType = NSBoxSeparator;
    NSStackView *layout = stack(@[toolbar, body, separator, output, _status, _sizes, _progress, actions],
                                 NSUserInterfaceLayoutOrientationVertical, 10);
    layout.detachesHiddenViews = NO;
    _progress.hidden = YES;
    layout.translatesAutoresizingMaskIntoConstraints = NO;
    NSView *content = _window.contentView;
    [content addSubview:layout];
    [NSLayoutConstraint activateConstraints:@[
        [layout.leadingAnchor constraintEqualToAnchor:content.leadingAnchor constant:22],
        [layout.trailingAnchor constraintEqualToAnchor:content.trailingAnchor constant:-22],
        [layout.topAnchor constraintEqualToAnchor:content.topAnchor constant:19],
        [layout.bottomAnchor constraintEqualToAnchor:content.bottomAnchor constant:-16],
        [toolbar.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [body.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [separator.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [output.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [_status.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [_sizes.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [_progress.widthAnchor constraintEqualToAnchor:layout.widthAnchor],
        [_progress.heightAnchor constraintEqualToConstant:10],
        [actions.widthAnchor constraintEqualToAnchor:layout.widthAnchor]
    ]];
    [self updateFiles];
}

- (void)updateFiles {
    [_table reloadData];
    _fileCount.stringValue = _inputs.count
        ? [[self tr:"item_count"] stringByReplacingOccurrencesOfString:@"{count}"
                                                         withString:[@(_inputs.count) stringValue]]
        : [[self tr:"drop_hint"] componentsSeparatedByString:@"\n"].firstObject;
    [self edited];
}

- (void)edited {
    NSString *format = selection(_format);
    NSString *extension = [format isEqualToString:@"gzip"] ? @"gz" : format;
    _suffix.stringValue = [@"." stringByAppendingString:extension];
    _folder.stringValue = _directory ? _directory.path.stringByAbbreviatingWithTildeInPath : @"";
    _folder.toolTip = _directory.path;
    _status.stringValue = _inputs.count ? @"" : [self tr:"input_required"];
    _sizes.stringValue = @"";
    [self refreshButtons];
}

- (void)refreshButtons {
    BOOL busy = _job != nullptr;
    NSString *format = selection(_format);
    BOOL zip = [format isEqualToString:@"zip"];
    BOOL seven = [format isEqualToString:@"7z"];
    BOOL bloatli = is_bloatli(format);
    BOOL hasMtime = supports_mtime(format);
    BOOL customTime = hasMtime && [selection(_mtime) isEqualToString:@"custom"];
    _addFiles.enabled = _addFolders.enabled = _browse.enabled = _format.enabled = !busy;
    _maximize.enabled = _name.enabled = _settings.enabled = !busy;
    _clear.enabled = !busy && _inputs.count;
    _ratio.enabled = _targetUnit.enabled = !busy && _maximize.state == NSControlStateValueOff;
    _remove.enabled = !busy && _table.numberOfSelectedRows > 0;
    _codec.enabled = !busy && seven;
    _level.enabled = !busy && bloatli;
    _encryption.enabled = !busy && (zip || seven);
    _password.enabled = _encryption.enabled && _encryption.indexOfSelectedItem > 0;
    _mtime.enabled = !busy && hasMtime;
    _customTime.enabled = !busy && customTime;
    _customTimeRow.hidden = !customTime;
    _preview.enabled = _create.enabled = !busy && _inputs.count && _directory;
    _cancel.enabled = busy && !_job->cancelled.load(std::memory_order_relaxed);
    _reveal.enabled = !busy && _lastArchive;
}

- (void)optionsChanged:(id)sender {
    if (sender == _format) {
        NSString *format = selection(_format);
        NSString *previousEncryption = selection(_encryption);
        BOOL zip = [format isEqualToString:@"zip"];
        BOOL seven = [format isEqualToString:@"7z"];
        if (!seven)
            [_codec selectItemAtIndex:[format hasSuffix:@"xz"] ? 1 : 0];
        [_encryption removeAllItems];
        addOption(_encryption, [self tr:"none"], @"none");
        if (zip || seven)
            addOption(_encryption, @"AES-256", @"aes256");
        if (zip)
            addOption(_encryption, [self tr:"zipcrypto_short"], @"zipcrypto");
        NSInteger retained = previousEncryption
            ? [_encryption.menu indexOfItemWithRepresentedObject:previousEncryption] : 0;
        [_encryption selectItemAtIndex:retained < 0 ? 0 : retained];
        BOOL bloatli = is_bloatli(format);
        if (bloatli != _showingBloatli) {
            NSControlStateValue previous = _maximize.state;
            _maximize.state = _inactiveMaximum;
            _inactiveMaximum = previous;
            _showingBloatli = bloatli;
        }
    }
    if (sender == _targetUnit) {
        // Keep ratio and byte-size text inputs independent across mode switches.
        BOOL nextUsingSize = ![selection(_targetUnit) isEqualToString:@"%"];
        if (nextUsingSize != _usingSize) {
            if (nextUsingSize) {
                _savedRatio = [_ratio.stringValue copy];
                _ratio.stringValue = _savedSize;
            } else {
                _savedSize = [_ratio.stringValue copy];
                _ratio.stringValue = _savedRatio;
            }
            _usingSize = nextUsingSize;
            NSString *noteKey = _usingSize ? @"size_brief" : @"ratio_brief";
            [_labels setObject:noteKey forKey:_targetNote];
            _targetNote.stringValue = [self tr:noteKey.UTF8String];
            [_ratio setAccessibilityLabel:[self tr:_usingSize ? "target_size_label" : "target_short"]];
        }
    }
    if (sender == _mtime && [selection(_mtime) isEqualToString:@"custom"] &&
        _customTime.stringValue.length == 0)
        _customTime.stringValue = string(evihcra::current_local_time_string());
    if (_encryption.indexOfSelectedItem == 0)
        _password.stringValue = @"";
    [self edited];
}

- (void)controlTextDidChange:(NSNotification *)notification {
    (void)notification;
    [self edited];
}

- (void)addInputs:(id)sender {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseFiles = sender == _addFiles;
    panel.canChooseDirectories = sender == _addFolders;
    panel.allowsMultipleSelection = YES;
    panel.resolvesAliases = NO;
    [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK)
            [self acceptURLs:panel.URLs];
    }];
}

- (void)acceptURLs:(NSArray<NSURL *> *)urls {
    for (NSURL *url in urls) {
        if (![_inputs containsObject:url])
            [_inputs addObject:url];
    }
    if (!_directory)
        _directory = _inputs.firstObject.URLByDeletingLastPathComponent;
    [self updateFiles];
}

- (void)removeInputs:(id)sender {
    (void)sender;
    [_inputs removeObjectsAtIndexes:_table.selectedRowIndexes];
    [_table deselectAll:nil];
    [self updateFiles];
}

- (void)clearInputs:(id)sender {
    (void)sender;
    [_inputs removeAllObjects];
    [self updateFiles];
}

- (void)chooseFolder:(id)sender {
    (void)sender;
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = YES;
    panel.canChooseFiles = NO;
    panel.canCreateDirectories = YES;
    panel.directoryURL = _directory;
    [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
        if (response == NSModalResponseOK) {
            self->_directory = panel.URL;
            [self edited];
        }
    }];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)tableView {
    (void)tableView;
    return static_cast<NSInteger>(_inputs.count);
}

- (NSView *)tableView:(NSTableView *)tableView viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    NSTextField *cell = [tableView makeViewWithIdentifier:column.identifier owner:self];
    if (!cell) {
        cell = [NSTextField labelWithString:@""];
        cell.identifier = column.identifier;
        cell.lineBreakMode = NSLineBreakByTruncatingMiddle;
    }
    NSURL *file = _inputs[static_cast<NSUInteger>(row)];
    if ([column.identifier isEqualToString:@"file_name"]) {
        cell.stringValue = file.lastPathComponent;
    } else if ([column.identifier isEqualToString:@"size"]) {
        NSNumber *size = nil;
        NSNumber *folder = nil;
        [file getResourceValue:&folder forKey:NSURLIsDirectoryKey error:nullptr];
        [file getResourceValue:&size forKey:NSURLFileSizeKey error:nullptr];
        cell.stringValue = folder.boolValue ? [self tr:"folder"]
                                           : size ? archiveSize(size.unsignedLongLongValue) : @"";
    } else {
        cell.stringValue = file.URLByDeletingLastPathComponent.path.stringByAbbreviatingWithTildeInPath;
    }
    cell.toolTip = file.path;
    return cell;
}

- (void)tableViewSelectionDidChange:(NSNotification *)notification {
    (void)notification;
    [self refreshButtons];
}

- (NSDragOperation)tableView:(NSTableView *)tableView validateDrop:(id<NSDraggingInfo>)info
                  proposedRow:(NSInteger)row proposedDropOperation:(NSTableViewDropOperation)operation {
    (void)row;
    (void)operation;
    if (_job || ![info.draggingPasteboard canReadObjectForClasses:@[NSURL.class]
                                                         options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}])
        return NSDragOperationNone;
    [tableView setDropRow:-1 dropOperation:NSTableViewDropOn];
    return NSDragOperationCopy;
}

- (BOOL)tableView:(NSTableView *)tableView acceptDrop:(id<NSDraggingInfo>)info
              row:(NSInteger)row dropOperation:(NSTableViewDropOperation)operation {
    (void)tableView;
    (void)row;
    (void)operation;
    if (_job)
        return NO;
    NSArray<NSURL *> *urls = [info.draggingPasteboard readObjectsForClasses:@[NSURL.class]
                                                                  options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}];
    if (!urls.count)
        return NO;
    [self acceptURLs:urls];
    return YES;
}

- (void)start:(NSButton *)sender {
    if (_job || !_inputs.count || !_directory || ![_window makeFirstResponder:nil])
        return;

    NSString *name = [_name.stringValue
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (name.length == 0 || [name containsString:@"/"] || [name isEqualToString:@"."] ||
        [name isEqualToString:@".."]) {
        _status.stringValue = [self tr:"output_required"];
        return;
    }
    if (![name.lowercaseString hasSuffix:_suffix.stringValue])
        name = [name stringByAppendingString:_suffix.stringValue];

    auto job = std::make_shared<Job>();
    auto &options = job->options;
    NSString *format = selection(_format);
    BOOL bloatli = is_bloatli(format);
    options.format = format.UTF8String;
    options.codec = bloatli ? "bloatli" : selection(_codec).UTF8String;
    // Only Bloatli formats carry a level; other formats keep the default 11.
    if (bloatli)
        options.bloatli_quality = [selection(_level) intValue];
    options.encryption = selection(_encryption).UTF8String;
    BOOL hasMtime = supports_mtime(format);
    NSString *mtimeMode = hasMtime ? selection(_mtime) : @"source";
    options.mtime_mode = mtimeMode ? mtimeMode.UTF8String : "source";
    if (options.mtime_mode == "custom")
        options.custom_mtime = _customTime.stringValue.UTF8String;
    options.maximize = _maximize.state == NSControlStateValueOn;
    if (!options.maximize) {
        NSString *unit = selection(_targetUnit);
        if ([unit isEqualToString:@"%"]) {
            NSScanner *number = [NSScanner scannerWithString:_ratio.stringValue];
            number.locale = NSLocale.currentLocale;
            if (![number scanDouble:&options.target] || !number.isAtEnd ||
                !std::isfinite(options.target) || options.target <= 0) {
                _status.stringValue = [self tr:"number"];
                return;
            }
        } else {
            NSString *value = [_ratio.stringValue
                stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
            NSString *separator = NSLocale.currentLocale.decimalSeparator;
            if (separator.length && ![separator isEqualToString:@"."] && ![value containsString:@"."])
                value = [value stringByReplacingOccurrencesOfString:separator withString:@"."];
            std::string size = [NSString stringWithFormat:@"%@ %@", value, unit].UTF8String;
            try {
                options.target_size = evihcra::parse_byte_size(size, false);
            } catch (const evihcra::Error &error) {
                _status.stringValue = [self tr:error.key.c_str()];
                return;
            }
        }
    }
    if (options.encryption != "none")
        options.password = _password.stringValue.UTF8String;
    for (NSURL *input in _inputs)
        options.inputs.push_back(path(input));
    NSURL *destination = [_directory URLByAppendingPathComponent:name isDirectory:NO];
    options.output = path(destination);
    BOOL writing = sender == _create;
    auto language = _language;

    _job = job;
    _status.stringValue = [self tr:"working"];
    _sizes.stringValue = @"";
    _progress.hidden = NO;
    _progress.indeterminate = YES;
    _progress.doubleValue = 0;
    [_progress startAnimation:nil];
    [self refreshButtons];

    __weak EvihcraApp *owner = self;
    _timer = [NSTimer scheduledTimerWithTimeInterval:0.15 repeats:YES block:^(NSTimer *timer) {
        (void)timer;
        [owner updateProgress];
    }];

    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *failure = nil;
            NSString *sizes = nil;
            try {
                evihcra::Control control{&job->cancelled, [&](std::uint64_t done, std::uint64_t total) {
                    job->done.store(done, std::memory_order_relaxed);
                    job->total.store(total, std::memory_order_relaxed);
                }};
                auto plan = writing ? evihcra::create_archive(job->options, control)
                                    : evihcra::plan_archive(job->options, control);
                NSString *ratio = plan.source_size
                    ? [[NSNumberFormatter localizedStringFromNumber:@(plan.ratio)
                                                        numberStyle:NSNumberFormatterDecimalStyle]
                        stringByAppendingString:@"%"]
                    : localized(language, "not_applicable");
                sizes = [NSString stringWithFormat:@"%@ %@   →   %@ %@    ·    %@ %@",
                         localized(language, "original_short"), archiveSize(plan.source_size),
                         localized(language, "archive_size"), archiveSize(plan.archive_size),
                         localized(language, "actual_ratio"), ratio];
                if (job->options.target_size)
                    sizes = [sizes stringByAppendingFormat:@"    ·    %@ %@%lld B",
                             localized(language, "difference"), plan.size_error >= 0 ? @"+" : @"",
                             static_cast<long long>(plan.size_error)];
            } catch (const evihcra::Error &error) {
                failure = localized(language, error.key.c_str());
                if (error.key != error.what())
                    failure = [failure stringByAppendingFormat:@" %@", string(error.what())];
            } catch (const std::exception &error) {
                failure = [localized(language, "filesystem") stringByAppendingFormat:@" %@", string(error.what())];
            }
            std::fill(job->options.password.begin(), job->options.password.end(), '\0');
            dispatch_async(dispatch_get_main_queue(), ^{
                [owner finishWithError:failure sizes:sizes destination:writing ? destination : nil];
            });
        }
    });
}

- (void)updateProgress {
    if (!_job)
        return;
    auto total = _job->total.load(std::memory_order_relaxed);
    if (total == 0)
        return;
    if (_progress.indeterminate) {
        [_progress stopAnimation:nil];
        _progress.indeterminate = NO;
    }
    auto done = _job->done.load(std::memory_order_relaxed);
    _progress.doubleValue = std::min(1.0, static_cast<double>(done) / static_cast<double>(total));
}

- (void)finishWithError:(NSString *)error sizes:(NSString *)sizes destination:(NSURL *)destination {
    [_timer invalidate];
    _timer = nil;
    [_progress stopAnimation:nil];
    _progress.hidden = YES;
    _progress.indeterminate = YES;
    _job.reset();
    // Preserve the password across preview, but clear every completed create
    // attempt, including cancellation and errors.
    if (destination)
        _password.stringValue = @"";
    if (!error && destination) {
        _lastArchive = destination;
    }
    _status.stringValue = error ? error : [self tr:destination ? "done" : "estimate"];
    _sizes.stringValue = sizes ? sizes : @"";
    [self refreshButtons];

    if (_quitAfterJob)
        [NSApp replyToApplicationShouldTerminate:YES];
    else if (_closeAfterJob)
        [_window close];
}

- (void)cancel:(id)sender {
    (void)sender;
    if (_job) {
        _job->cancelled.store(true, std::memory_order_relaxed);
        _status.stringValue = [self tr:"cancel_pending"];
        [self refreshButtons];
    }
}

- (void)revealOutput:(id)sender {
    (void)sender;
    if (_lastArchive)
        [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[_lastArchive]];
}

- (void)help:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.messageText = [self tr:"help_menu"];
    alert.informativeText = [self tr:"ui_help"];
    [alert beginSheetModalForWindow:_window completionHandler:nil];
}

- (void)about:(id)sender {
    (void)sender;
    NSAlert *alert = [[NSAlert alloc] init];
    alert.icon = NSApp.applicationIconImage;
    alert.messageText = [NSString stringWithFormat:@"Evihcra %s", EVIHCRA_VERSION];
    alert.informativeText = @"Henglie / EternalBlaze\nhttps://github.com/Henglie/Evihcra";
    [alert addButtonWithTitle:[self tr:"close"]];
    [alert addButtonWithTitle:[self tr:"donate"]];
    [alert beginSheetModalForWindow:_window completionHandler:^(NSModalResponse response) {
        if (response != NSAlertSecondButtonReturn)
            return;
        NSString *imagePath = [NSBundle.mainBundle pathForResource:@"contribution" ofType:@"jpg"];
        if (!imagePath)
            return;
        NSAlert *support = [[NSAlert alloc] init];
        support.messageText = [self tr:"donate_title"];
        support.informativeText = [self tr:"donate_hint"];
        NSImageView *view = [[NSImageView alloc] initWithFrame:NSMakeRect(0, 0, 320, 320)];
        view.image = [[NSImage alloc] initWithContentsOfFile:imagePath];
        view.imageScaling = NSImageScaleProportionallyUpOrDown;
        support.accessoryView = view;
        [support beginSheetModalForWindow:self->_window completionHandler:nil];
    }];
}

- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    if (!_job)
        return YES;
    _closeAfterJob = YES;
    [self cancel:nil];
    return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    (void)sender;
    if (!_job)
        return NSTerminateNow;
    _quitAfterJob = YES;
    [self cancel:nil];
    return NSTerminateLater;
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)sender {
    (void)sender;
    return YES;
}
@end

int main(int argc, char **argv) {
    if (argc > 1) {
        std::string command = argv[1];
        if (command == "create" || command == "plan" || command == "formats" ||
            command == "decompress" || command == "test" || command == "help" ||
            (!command.empty() && command.front() == '-'))
            return evihcra::run_cli({argv, argv + argc});
    }
    @autoreleasepool {
        NSApplication *app = NSApplication.sharedApplication;
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        __attribute__((objc_precise_lifetime)) EvihcraApp *delegate = [[EvihcraApp alloc] init];
        app.delegate = delegate;
        [app run];
    }
    return 0;
}
