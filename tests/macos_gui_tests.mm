#include <algorithm>
#include <cmath>
#include <iterator>
// Run the actual AppKit delegate and controls on the main thread. The production
// entry point is renamed only in this test translation unit.
#define main evihcra_application_entry
#include "../src/macos/main.mm"
#undef main
#include <fstream>
#include <functional>
#include <iostream>
#include <vector>

@interface EvihcraTestDrop : NSObject
@property(nonatomic, strong) NSPasteboard *draggingPasteboard;
@end
@implementation EvihcraTestDrop
@end

namespace {
void require(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}
void waitFor(const std::function<bool()> &predicate, double seconds = 30) {
    NSDate *deadline = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (!predicate()) {
        if (deadline.timeIntervalSinceNow <= 0)
            throw std::runtime_error("AppKit task timed out");
        [NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode
                              beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.02]];
    }
}
template <class T> T field(EvihcraApp *app, NSString *key) {
    return (T)[app valueForKey:key];
}
bool hasPartial(const evihcra::fs::path &root) {
    for (const auto &entry : evihcra::fs::directory_iterator(root))
        if (entry.path().extension() == ".tmp" && entry.file_size() > 262144)
            return true;
    return false;
}
}

int main(int argc, char **argv) {
    @autoreleasepool {
        try {
            require(argc == 2, "Expected a new GUI fixture directory");
            auto root = evihcra::fs::absolute(argv[1]);
            require(evihcra::fs::create_directory(root), "GUI fixture directory must be new");
            root = evihcra::fs::canonical(root);
            auto source = root / evihcra::fs::u8path("测试 sample.bin");
            {
                std::ofstream file(source, std::ios::binary);
                for (unsigned i = 0; i < 65537; ++i)
                    file.put(static_cast<char>(i % 251));
            }
            NSApplication *application = NSApplication.sharedApplication;
            [application setActivationPolicy:NSApplicationActivationPolicyRegular];
            __attribute__((objc_precise_lifetime)) EvihcraApp *app = [[EvihcraApp alloc] init];
            // The test pumps the main run loop itself; it does not install an
            // application delegate which could terminate before assertions finish.
            [app applicationDidFinishLaunching:nil];
            NSWindow *window = field<NSWindow *>(app, @"_window");
            [window.contentView layoutSubtreeIfNeeded];
            NSButton *create = field<NSButton *>(app, @"_create");
            NSButton *preview = field<NSButton *>(app, @"_preview");
            NSButton *cancel = field<NSButton *>(app, @"_cancel");
            NSButton *maximize = field<NSButton *>(app, @"_maximize");
            NSTextField *name = field<NSTextField *>(app, @"_name");
            NSTextField *status = field<NSTextField *>(app, @"_status");
            NSTextField *ratio = field<NSTextField *>(app, @"_ratio");
            NSTextField *targetNote = field<NSTextField *>(app, @"_targetNote");
            NSTextField *sizes = field<NSTextField *>(app, @"_sizes");
            NSSecureTextField *password = field<NSSecureTextField *>(app, @"_password");
            NSProgressIndicator *progress = field<NSProgressIndicator *>(app, @"_progress");
            NSPopUpButton *encryption = field<NSPopUpButton *>(app, @"_encryption");
            NSPopUpButton *format = field<NSPopUpButton *>(app, @"_format");
            NSPopUpButton *codec = field<NSPopUpButton *>(app, @"_codec");
            NSPopUpButton *level = field<NSPopUpButton *>(app, @"_level");
            NSPopUpButton *mtime = field<NSPopUpButton *>(app, @"_mtime");
            NSTextField *customTime = field<NSTextField *>(app, @"_customTime");
            NSPopUpButton *targetUnit = field<NSPopUpButton *>(app, @"_targetUnit");
            NSTableView *table = field<NSTableView *>(app, @"_table");
            NSGridView *grid = (NSGridView *)ratio.superview.superview;
            require([grid cellAtColumnIndex:1 rowIndex:3].contentView == ratio.superview &&
                        [grid cellAtColumnIndex:1 rowIndex:4].contentView == maximize,
                    "Target and Maximize occupy consecutive options rows");
            auto requireRowSpacing = [&](const char *message) {
                CGFloat gap = NSMinY(ratio.superview.frame) - NSMaxY(maximize.frame);
                require(std::abs(gap - grid.rowSpacing) <= 1.0, message);
            };
            requireRowSpacing("Target and Maximize use the grid spacing at launch");
            NSRect originalFrame = window.frame;
            NSRect tallerFrame = originalFrame;
            tallerFrame.size.height = 760;
            [window setFrame:tallerFrame display:NO];
            [window.contentView layoutSubtreeIfNeeded];
            requireRowSpacing("Target and Maximize use the grid spacing after resizing");
            [window setFrame:originalFrame display:NO];
            [window.contentView layoutSubtreeIfNeeded];

            NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
            NSString *savedLanguage = [defaults stringForKey:@"language"];
            NSString *preferredLanguage = savedLanguage ? savedLanguage : NSLocale.preferredLanguages.firstObject;
            NSString *originalLanguage = string(evihcra::language_from_locale(
                preferredLanguage ? preferredLanguage.UTF8String : ""));
            NSString *originalCustomTime = customTime.stringValue;
            NSMenuItem *layoutLanguage = [[NSMenuItem alloc] init];
            for (NSString *language in @[@"fr", @"ru"]) {
                layoutLanguage.representedObject = language;
                [app changeLanguage:layoutLanguage];
                [targetUnit selectItemWithTitle:@"MiB"];
                [app optionsChanged:targetUnit];
                [mtime selectItemAtIndex:2];
                [app optionsChanged:mtime];
                NSArray<NSView *> *controls = @[format, codec, level, ratio.superview, encryption,
                                               password, mtime, customTime, maximize];
                [window setContentSize:NSMakeSize(960, 760)];
                [window.contentView layoutSubtreeIfNeeded];
                std::vector<CGFloat> baselineHeights;
                for (NSView *control in controls) {
                    CGFloat height = NSHeight(control.frame);
                    require(height >= 12.0, control == maximize ? "Localized Maximize has a usable baseline height"
                                                                : "Localized options row has a usable baseline height");
                    baselineHeights.push_back(height);
                }
                [window setContentSize:window.contentMinSize];
                [window.contentView layoutSubtreeIfNeeded];
                for (NSUInteger i = 0; i < controls.count; ++i) {
                    NSView *control = controls[i];
                    require(NSHeight(control.frame) >= baselineHeights[i] - 0.5,
                            control == maximize ? "Localized Maximize retains its height"
                                                : "Localized size and custom time rows retain their height");
                }
                requireRowSpacing("Target and Maximize use the grid spacing with localized size and custom time");
            }
            [mtime selectItemAtIndex:0];
            [app optionsChanged:mtime];
            customTime.stringValue = originalCustomTime;
            [targetUnit selectItemWithTitle:@"%"];
            [app optionsChanged:targetUnit];
            layoutLanguage.representedObject = originalLanguage;
            [app changeLanguage:layoutLanguage];
            if (savedLanguage)
                [defaults setObject:savedLanguage forKey:@"language"];
            else
                [defaults removeObjectForKey:@"language"];
            [window setFrame:originalFrame display:NO];
            [window.contentView layoutSubtreeIfNeeded];

            require(window.visible && !create.enabled, "Empty native window disables creation");
            require([selection(targetUnit) isEqualToString:@"%"], "Target defaults to percentage");
            maximize.state = NSControlStateValueOn;
            [app optionsChanged:maximize];
            require(!ratio.enabled && !targetUnit.enabled, "Maximize disables target controls");
            maximize.state = NSControlStateValueOff;
            [app optionsChanged:maximize];
            require(ratio.enabled && targetUnit.enabled, "Turning maximize off enables target controls");

            NSURL *input = [NSURL fileURLWithPath:string(evihcra::utf8(source))];
            EvihcraTestDrop *drop = [[EvihcraTestDrop alloc] init];
            drop.draggingPasteboard = [NSPasteboard pasteboardWithUniqueName];
            [drop.draggingPasteboard writeObjects:@[input]];
            require([app tableView:table validateDrop:(id<NSDraggingInfo>)drop proposedRow:0
                     proposedDropOperation:NSTableViewDropOn] == NSDragOperationCopy,
                    "Native table accepts file URL drops");
            require([app tableView:table acceptDrop:(id<NSDraggingInfo>)drop row:0
                     dropOperation:NSTableViewDropOn], "Drop delegate consumes the file URL");
            require(table.numberOfRows == 1 && create.enabled, "Dropped input enables creation");
            [app acceptURLs:@[input]];
            require(table.numberOfRows == 1, "Duplicate URL is not added twice");
            [drop.draggingPasteboard releaseGlobally];

            for (const auto &language : evihcra::languages()) {
                NSMenuItem *item = [[NSMenuItem alloc] init];
                item.representedObject = string(language);
                [app changeLanguage:item];
                require([create.title isEqualToString:string(evihcra::text("create", language))],
                        "Creation caption follows each locale");
                require(window.contentView.userInterfaceLayoutDirection ==
                            (language == "ar" ? NSUserInterfaceLayoutDirectionRightToLeft
                                              : NSUserInterfaceLayoutDirectionLeftToRight),
                        "Arabic switches the actual root view to RTL");
            }
            NSMenuItem *english = [[NSMenuItem alloc] init];
            english.representedObject = @"en";
            [app changeLanguage:english];
            require(NSApp.mainMenu.numberOfItems == 3, "Application, Edit and Help menus exist");
            require([NSApp.mainMenu itemAtIndex:1].submenu.numberOfItems == 4,
                    "Edit menu includes cut/copy/paste/select all");

            name.stringValue = @"plain";
            [app edited];
            [app start:preview];
            require(!progress.hidden && cancel.enabled, "Preview exposes task state");
            waitFor([&] { return progress.hidden; });
            require(!evihcra::fs::exists(root / "plain.zip") && create.enabled,
                    "Preview writes no archive and restores controls");
            [app start:create];
            waitFor([&] { return progress.hidden; });
            require(evihcra::fs::exists(root / "plain.zip") &&
                        [status.stringValue isEqualToString:@"Created"], "Native create succeeds");
            require(field<NSButton *>(app, @"_reveal").enabled, "Finder reveal is enabled after create");

            [targetUnit selectItemWithTitle:@"KiB"];
            [app optionsChanged:targetUnit];
            require([ratio.stringValue isEqualToString:@"10"] &&
                        [targetNote.stringValue isEqualToString:localized("en", "size_brief")],
                    "Selecting KiB shows the default size and its note");
            NSMenuItem *french = [[NSMenuItem alloc] init];
            french.representedObject = @"fr";
            [app changeLanguage:french];
            require([targetNote.stringValue isEqualToString:localized("fr", "size_brief")] &&
                        [ratio.accessibilityLabel isEqualToString:localized("fr", "target_size_label")] &&
                        [targetUnit.accessibilityLabel isEqualToString:localized("fr", "target_unit")],
                    "Language changes localize the active size note and accessibility labels");
            [app changeLanguage:english];

            ratio.stringValue = @"0";
            [app start:preview];
            require(progress.hidden && !cancel.enabled &&
                        [status.stringValue isEqualToString:localized("en", "number")],
                    "Zero target size fails synchronously");

            ratio.stringValue = @"200";
            name.stringValue = @"target-size";
            auto targetArchive = root / "target-size.zip";
            [app start:preview];
            require(!progress.hidden && !targetUnit.enabled, "An active preview disables the target unit");
            waitFor([&] { return progress.hidden; });
            require(!evihcra::fs::exists(targetArchive) && [sizes.stringValue containsString:@"+0 B"],
                    "Target-size preview reports zero difference without writing an archive");
            [app start:create];
            waitFor([&] { return progress.hidden; });
            require(evihcra::fs::exists(targetArchive) && evihcra::fs::file_size(targetArchive) == 204800 &&
                        [status.stringValue isEqualToString:@"Created"], "Native create reaches the exact byte target");

            [targetUnit selectItemWithTitle:@"%"];
            [app optionsChanged:targetUnit];
            require([ratio.stringValue isEqualToString:@"300"] &&
                        [targetNote.stringValue isEqualToString:localized("en", "ratio_brief")],
                    "Selecting percentage restores the ratio and its note");
            [targetUnit selectItemWithTitle:@"MB"];
            [app optionsChanged:targetUnit];
            require([ratio.stringValue isEqualToString:@"200"], "Returning to size mode restores the saved value");

            [targetUnit selectItemWithTitle:@"B"];
            [app optionsChanged:targetUnit];
            ratio.stringValue = @"10K";
            [app start:preview];
            require(progress.hidden && !cancel.enabled &&
                        [status.stringValue isEqualToString:localized("en", "number")],
                    "A unit in the byte input fails synchronously");
            ratio.stringValue = @"10.5";
            [app start:preview];
            require(progress.hidden && !cancel.enabled &&
                        [status.stringValue isEqualToString:localized("en", "number")],
                    "A fractional byte target fails synchronously");
            [targetUnit selectItemWithTitle:@"GiB"];
            [app optionsChanged:targetUnit];
            ratio.stringValue = @"999999999999";
            [app start:preview];
            require(progress.hidden && !cancel.enabled &&
                        [status.stringValue isEqualToString:localized("en", "size_overflow")],
                    "An oversized GiB target fails synchronously");
            ratio.stringValue = @"200";
            [targetUnit selectItemWithTitle:@"%"];
            [app optionsChanged:targetUnit];

            auto previousMaximum = maximize.state;
            [format selectItemAtIndex:[format.menu indexOfItemWithRepresentedObject:@"br"]];
            [app optionsChanged:format];
            require(level.enabled && level.indexOfSelectedItem == 11 &&
                        maximize.state == NSControlStateValueOn, "Bloatli presets default to 11");
            [level selectItemAtIndex:3];
            [app optionsChanged:level];
            name.stringValue = @"native-level-3";
            [app start:create];
            waitFor([&] { return progress.hidden; });
            auto bloatli = root / "native-level-3.br";
            auto restored = root / "restored.bin";
            require(evihcra::decode_bloatli(bloatli, restored).output_bytes == evihcra::fs::file_size(source),
                    "AppKit Bloatli output decodes");
            std::ifstream left(source, std::ios::binary), right(restored, std::ios::binary);
            require(std::equal(std::istreambuf_iterator<char>(left), std::istreambuf_iterator<char>(),
                               std::istreambuf_iterator<char>(right), std::istreambuf_iterator<char>()),
                    "AppKit Bloatli restores the original bytes");
            [format selectItemAtIndex:0];
            [app optionsChanged:format];
            require(!level.enabled && maximize.state == previousMaximum, "Return to the previous ZIP mode");

            require(mtime.enabled && !customTime.enabled, "Default mtime hides custom timestamp");
            [mtime selectItemAtIndex:2];
            [app optionsChanged:mtime];
            require(customTime.enabled && customTime.stringValue.length == 19,
                    "Custom mtime prefills current timestamp");
            customTime.stringValue = @"2025-06-15 14:30:40";
            name.stringValue = @"custom-mtime";
            [app start:create];
            waitFor([&] { return progress.hidden; });
            require(evihcra::fs::exists(root / "custom-mtime.zip") &&
                        [status.stringValue isEqualToString:@"Created"],
                    "Custom mtime create succeeds");
            [mtime selectItemAtIndex:0];
            [app optionsChanged:mtime];
            require(!customTime.enabled, "Returning to source mtime disables custom field");

            name.stringValue = @"encrypted";
            [encryption selectItemAtIndex:1];
            [app optionsChanged:encryption];
            password.stringValue = @"gui-test-011";
            [app start:preview];
            waitFor([&] { return progress.hidden; });
            require([password.stringValue isEqualToString:@"gui-test-011"],
                    "Encrypted preview preserves password for create");
            [app start:create];
            waitFor([&] { return progress.hidden; });
            require(evihcra::fs::exists(root / "encrypted.zip") && password.stringValue.length == 0,
                    "Successful create clears password");
            name.stringValue = @"plain";
            password.stringValue = @"gui-test-011";
            [app start:create];
            waitFor([&] { return progress.hidden; });
            require(password.stringValue.length == 0 &&
                        [status.stringValue containsString:@"Destination exists"],
                    "Failed create clears password and reports no-overwrite error");

            auto large = root / "cancel-input.bin";
            {
                std::ofstream file(large, std::ios::binary);
                file.seekp(16 * 1024 * 1024 - 1);
                file.put('x');
            }
            [app clearInputs:nil];
            [app acceptURLs:@[[NSURL fileURLWithPath:string(evihcra::utf8(large))]]];
            [encryption selectItemAtIndex:0];
            [app optionsChanged:encryption];
            maximize.state = NSControlStateValueOn;
            [app optionsChanged:maximize];
            name.stringValue = @"cancelled";
            [app start:create];
            waitFor([&] { return hasPartial(root); });
            [app updateProgress];
            require(!progress.indeterminate && progress.doubleValue > 0 && progress.doubleValue <= 1,
                    "Processed bytes drive determinate progress");
            require([app tableView:table validateDrop:(id<NSDraggingInfo>)drop proposedRow:0
                     proposedDropOperation:NSTableViewDropOn] == NSDragOperationNone,
                    "Active tasks reject new drops");
            [app cancel:cancel];
            waitFor([&] { return progress.hidden; });
            require(!evihcra::fs::exists(root / "cancelled.zip") &&
                        [status.stringValue containsString:@"Cancelled"], "Cancellation does not commit output");
            for (const auto &entry : evihcra::fs::directory_iterator(root))
                require(entry.path().extension() != ".tmp", "Cancellation leaves no temporary output");

            name.stringValue = @"close-during-task";
            [app start:create];
            require(![app windowShouldClose:window], "Close waits for worker cancellation");
            waitFor([&] { return progress.hidden && !window.visible; });
            require(!evihcra::fs::exists(root / "close-during-task.zip"), "Close cancels without output");
            std::ofstream report(root / "gui-report.json");
            report << "{\"status\":\"PASS\",\"checks\":[\"native controls\",\"drop delegate\","
                      "\"duplicate input\",\"eight locales and RTL\",\"edit menu\",\"preview\","
                      "\"ZIP create\",\"encrypted preview/create\",\"error password cleanup\","
                      "\"determinate progress\",\"cancel partial write\",\"close during task\","
                      "\"target size controls\",\"target size validation\",\"target size preview/create\"],"
                      "\"limits\":\"Automated delegate/control checks; no physical Finder drag or manual visual acceptance.\"}\n";
            require(report.good(), "GUI report is writable");
            std::cout << "Native AppKit workflow checks passed\n";
            return 0;
        } catch (const std::exception &error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}
