#import "../src/MacmdvApp.mm"

@interface ReaderTestWindow : NSWindow
@property(nonatomic) BOOL testKey;
@end

@implementation ReaderTestWindow
- (BOOL)isKeyWindow { return self.testKey; }
@end

static void CheckReader(BOOL condition, const char* message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

static NSData* ReaderPixels(MdvReaderView* reader)
{
    NSBitmapImageRep* bitmap = [reader bitmapImageRepForCachingDisplayInRect:reader.bounds];
    [reader cacheDisplayInRect:reader.bounds toBitmapImageRep:bitmap];
    return [NSData dataWithBytes:bitmap.bitmapData length:bitmap.bytesPerRow * bitmap.pixelsHigh];
}

static void Arrow(MdvReaderView* reader, unichar key, NSEventModifierFlags modifiers = 0)
{
    NSString* characters = [NSString stringWithCharacters:&key length:1];
    NSEvent* event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
        modifierFlags:modifiers | NSEventModifierFlagFunction | NSEventModifierFlagNumericPad
        timestamp:0 windowNumber:reader.window.windowNumber context:nil
        characters:characters charactersIgnoringModifiers:characters isARepeat:NO keyCode:0];
    [reader keyDown:event];
}

static void CheckNavigation(MdvReaderView* reader, NSWindow* window)
{
    NSScrollView* scroll = [[NSScrollView alloc] initWithFrame:window.contentView.bounds];
    scroll.hasVerticalScroller = YES;
    window.contentView = scroll;
    reader.verticallyResizable = YES;
    reader.horizontallyResizable = NO;
    reader.textContainer.widthTracksTextView = YES;
    reader.textContainer.containerSize = NSMakeSize(scroll.contentSize.width, CGFLOAT_MAX);
    scroll.documentView = reader;
    NSMutableString* text = [NSMutableString string];
    for (int line = 0; line < 100; ++line) [text appendString:@"A line of reader text.\n"];
    reader.string = text;
    [reader sizeToFit];
    [window makeFirstResponder:reader];
    [reader setSelectedRange:NSMakeRange(2, 0)];
    [scroll.contentView scrollToPoint:NSZeroPoint];
    Arrow(reader, NSRightArrowFunctionKey);
    CheckReader(reader.selectedRange.location == 3, "right arrow moves the caret");
    Arrow(reader, NSLeftArrowFunctionKey);
    CheckReader(reader.selectedRange.location == 2, "left arrow moves the caret");
    Arrow(reader, NSDownArrowFunctionKey);
    CheckReader(reader.selectedRange.location > 2, "down arrow moves the caret to the next line");
    CheckReader(NSMinY(scroll.contentView.bounds) == 0, "visible caret movement does not scroll the reader");
    Arrow(reader, NSUpArrowFunctionKey);
    CheckReader(reader.selectedRange.location == 2, "up arrow returns to the previous line");
    Arrow(reader, NSRightArrowFunctionKey, NSEventModifierFlagShift);
    CheckReader(reader.selectedRange.location == 2 && reader.selectedRange.length == 1,
                "shift-arrow selects text");
    [reader setSelectedRange:NSMakeRange(2, 0)];
    Arrow(reader, NSDownArrowFunctionKey, NSEventModifierFlagShift);
    CheckReader(reader.selectedRange.location == 2 && reader.selectedRange.length > 1,
                "shift-down extends selection to the next line");
    [reader setSelectedRange:NSMakeRange(2, 0)];
    Arrow(reader, NSDownArrowFunctionKey, NSEventModifierFlagCommand);
    CheckReader(reader.selectedRange.location == reader.string.length &&
                reader.selectedRange.length == 0, "command-down moves to the document end");
    Arrow(reader, NSUpArrowFunctionKey, NSEventModifierFlagCommand);
    CheckReader(reader.selectedRange.location == 0, "command-up moves to the document start");
    [reader setSelectedRange:NSMakeRange(2, 0)];
    [scroll.contentView scrollToPoint:NSZeroPoint];
    for (int line = 0; line < 40; ++line) Arrow(reader, NSDownArrowFunctionKey);
    CheckReader(NSMinY(scroll.contentView.bounds) > 0 &&
                NSIntersectsRect([reader readerCaretRect], reader.visibleRect),
                "moving below the viewport scrolls to the caret");
    // Like Windows and Ubuntu: the view follows the caret one line at a time,
    // keeping it at the edge it crossed rather than jumping ahead.
    const CGFloat lineHeight = [reader.layoutManager lineFragmentRectForGlyphAtIndex:0 effectiveRange:NULL].size.height;
    CheckReader(std::fabs(NSMaxY([reader readerCaretRect]) - NSMaxY(scroll.contentView.bounds)) <= 1,
                "moving below the viewport keeps the caret at the bottom edge");
    const CGFloat before = NSMinY(scroll.contentView.bounds);
    Arrow(reader, NSDownArrowFunctionKey);
    CheckReader(std::fabs(NSMinY(scroll.contentView.bounds) - before - lineHeight) <= 1,
                "each further down arrow scrolls by one line");
    Arrow(reader, NSUpArrowFunctionKey);
    const NSUInteger lower = reader.selectedRange.location;
    for (int line = 0; line < 40; ++line) Arrow(reader, NSUpArrowFunctionKey);
    CheckReader(reader.selectedRange.location < lower &&
                NSMinY(scroll.contentView.bounds) == 0 &&
                NSIntersectsRect([reader readerCaretRect], reader.visibleRect),
                "moving above the viewport scrolls back to the caret");
    [reader setSelectedRange:NSMakeRange(10 * 23, 0)];
    [scroll.contentView scrollToPoint:NSMakePoint(0, NSMinY([reader readerCaretRect]))];
    [scroll reflectScrolledClipView:scroll.contentView];
    const CGFloat top = NSMinY(scroll.contentView.bounds);
    Arrow(reader, NSUpArrowFunctionKey);
    CheckReader(std::fabs(top - NSMinY(scroll.contentView.bounds) - lineHeight) <= 1 &&
                std::fabs(NSMinY([reader readerCaretRect]) - NSMinY(scroll.contentView.bounds)) <= 1,
                "moving above the viewport scrolls up by one line");
    CheckReader([reader.string isEqualToString:text] && !reader.editable,
                "caret navigation never changes the document");
    reader.string = @"A longer first line\nx\nA longer third line";
    [reader sizeToFit];
    [reader setSelectedRange:NSMakeRange(10, 0)];
    Arrow(reader, NSDownArrowFunctionKey);
    Arrow(reader, NSDownArrowFunctionKey);
    CheckReader(reader.selectedRange.location > 22, "vertical movement continues past a short line");
}

static void CheckHelp(NSWindow* owner)
{
    wavedsp::HelpTheme theme;
    theme.title = NSColor.redColor;
    theme.heading = NSColor.blueColor;
    theme.rule = NSColor.greenColor;
    NSAttributedString* help = wavedsp::HelpText(HelpMarkup(), theme);
    NSString* text = help.string;
    CheckReader([text hasPrefix:@"MacMDV Help"] && [text containsString:@"Show in Finder"] &&
                [text containsString:@"settings.ini"] && ![text containsString:@"Ctrl"] &&
                ![text containsString:@"**"], "help is the Mac text without markup");
    CheckReader([[help attribute:NSForegroundColorAttributeName atIndex:0 effectiveRange:nil] isEqual:NSColor.redColor],
                "help title uses the theme colour");
    const NSRange key = [text rangeOfString:@"⌘O\nOpen files"];
    CheckReader(key.location != NSNotFound, "shortcut keys are kept as table cells");
    NSParagraphStyle* style = [help attribute:NSParagraphStyleAttributeName atIndex:key.location effectiveRange:nil];
    NSTextTableBlock* block = (NSTextTableBlock*)style.textBlocks.firstObject;
    CheckReader([block isKindOfClass:NSTextTableBlock.class] && block.table.numberOfColumns == 2 &&
                [[help attribute:NSForegroundColorAttributeName atIndex:key.location effectiveRange:nil]
                    isEqual:NSColor.blueColor], "shortcut rows form a two column table");

    wavedsp::ShowHelp(owner, @"MacMDV Help", HelpMarkup(), theme);
    NSWindow* window = wavedsp::OpenHelpWindow();
    CheckReader(window != nil && window.visible && [window.title isEqualToString:@"MacMDV Help"] &&
                [((NSTextView*)window.firstResponder).string isEqualToString:text], "help opens in its own window");
    wavedsp::ShowHelp(owner, @"MacMDV Help", HelpMarkup(), theme);
    CheckReader(wavedsp::OpenHelpWindow() == window, "help reuses its window");
    [(NSTextView*)window.firstResponder cancelOperation:nil];
    CheckReader(wavedsp::OpenHelpWindow() == nil && !window.visible, "Escape closes help");
}

int main()
{
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        ReaderTestWindow* window = [[ReaderTestWindow alloc]
            initWithContentRect:NSMakeRect(0, 0, 500, 300)
                      styleMask:NSWindowStyleMaskTitled
                        backing:NSBackingStoreBuffered defer:NO];
        window.testKey = YES;
        MdvReaderView* reader = [[MdvReaderView alloc] initWithFrame:NSMakeRect(0, 0, 500, 300)];
        reader.string = @"Read-only reader\nSecond line";
        reader.editable = NO;
        reader.selectable = YES;
        reader.insertionPointColor = NSColor.redColor;
        window.contentView = reader;
        [window makeFirstResponder:reader];
        [reader setSelectedRange:NSMakeRange(3, 0)];
        [reader restartReaderCaret];
        CheckReader([reader readerCaretVisible], "focused read-only reader has a caret");
        NSRect first = [reader readerCaretRect];
        CheckReader(first.size.width == 2 && first.size.height > 0 &&
                    NSIntersectsRect(first, reader.bounds), "caret has a visible text position");
        NSData* visible = ReaderPixels(reader);
        window.testKey = NO;
        [reader restartReaderCaret];
        CheckReader(![reader readerCaretVisible], "inactive window hides the caret");
        CheckReader(![visible isEqualToData:ReaderPixels(reader)], "caret is actually painted");

        window.testKey = YES;
        [reader setSelectedRange:NSMakeRange(18, 0)];
        CheckReader(NSMinY([reader readerCaretRect]) > NSMinY(first), "caret follows selection to another line");
        [reader setSelectedRange:NSMakeRange(reader.string.length, 0)];
        CheckReader([reader readerCaretRect].size.height > 0, "caret works at the end of the document");
        [reader setSelectedRange:NSMakeRange(0, 4)];
        CheckReader(![reader readerCaretVisible], "text selection hides the caret");
        [reader setSelectedRange:NSMakeRange(3, 0)];
        [reader restartReaderCaret];
        visible = ReaderPixels(reader);
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.6]];
        CheckReader(![visible isEqualToData:ReaderPixels(reader)], "caret blinks");
        [window makeFirstResponder:nil];
        CheckReader(![reader readerCaretVisible], "unfocused reader hides the caret");
        [window makeFirstResponder:reader];
        [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
        CheckReader([ReaderPixels(reader) isEqualToData:visible],
                    "refocusing restores the caret without moving the selection");
        reader.string = @"";
        [reader setSelectedRange:NSMakeRange(0, 0)];
        CheckReader([reader readerCaretRect].size.height > 0, "empty reader has valid caret geometry");
        reader.string = @"Line\n";
        [reader setSelectedRange:NSMakeRange(reader.string.length, 0)];
        CheckReader([reader readerCaretRect].origin.y > first.origin.y, "caret follows a trailing newline");
        CheckReader(!reader.editable, "reader remains read-only");
        CheckNavigation(reader, window);
        CheckHelp(window);
        std::cout << "Reader caret tests passed.\n";
    }
}
