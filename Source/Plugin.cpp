#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_extra/juce_gui_extra.h>
using namespace juce;

static String ru (const char* s) { return String::fromUTF8 (s); }
static const Colour bg (0xff111218), panel (0xff1b1d27), accent (0xff8b5cf6), ink (0xfff1f0f7);

// Клик по отдельному русскому слову на странице отправляет его в плагин (Shift+клик — обычный переход)
static const char* pageScript = R"JS(
document.addEventListener('click', function (e) {
  var t = e.target;
  if (e.shiftKey || !t || t.children.length || t.closest('header,nav,button,input,select,label')) return;
  var w = (t.textContent || '').trim();
  if (!/^[а-яё]+(-[а-яё]+)?$/i.test(w)) return;
  e.preventDefault(); e.stopPropagation();
  location.href = 'https://lyricpad.invalid/?w=' + encodeURIComponent(w);
}, true);
window.lpSearch = function (q, noRedirect) {
  var i = Array.prototype.find.call(document.querySelectorAll('input'), function (x) {
    return /^(text|search|)$/.test(x.getAttribute('type') || '') && x.getClientRects().length;
  });
  if (!i) {
    if (!noRedirect) location.href = 'https://rifme.net/#lp=' + encodeURIComponent(q);
    return false;
  }
  i.focus(); i.value = q;
  i.dispatchEvent(new Event('input', { bubbles: true }));
  i.dispatchEvent(new Event('change', { bubbles: true }));
  var btn = Array.prototype.find.call(document.querySelectorAll('button, input[type=submit], input[type=button]'), function (x) {
    return /найти/i.test(x.value || x.textContent);
  }) || (i.form && i.form.querySelector('[type=submit], button'));
  if (btn) btn.click();
  else if (i.form) i.form.requestSubmit();
  else ['keydown', 'keypress', 'keyup'].forEach(function (n) {
    i.dispatchEvent(new KeyboardEvent(n, { key: 'Enter', keyCode: 13, which: 13, bubbles: true }));
  });
  return true;
};
(function () {
  var q = new URLSearchParams(location.hash.slice(1)).get('lp');
  if (!q) return;
  var tries = 0, timer = setInterval(function () {
    if (document.readyState === 'loading') return;
    if (window.lpSearch(q, true) || ++tries > 50) clearInterval(timer);
  }, 200);
})();
)JS";

struct Browser : WebBrowserComponent
{
    std::function<void (String)> onWord;
    using WebBrowserComponent::WebBrowserComponent;
    bool pageAboutToLoad (const String& url) override
    {
        if (! url.startsWith ("https://lyricpad.invalid/")) return true;
        if (onWord) onWord (URL::removeEscapeChars (url.fromFirstOccurrenceOf ("?w=", false, false)));
        return false;
    }
    void newWindowAttemptingToLoad (const String& url) override { goToURL (url); }
    static Options options()
    {
        auto data = File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("LyricPad");
        return Options().withBackend (Options::Backend::webview2)
            .withWinWebView2Options (Options::WinWebView2().withUserDataFolder (data))
            .withKeepPageLoadedWhenBrowserIsHidden()
            .withNativeIntegrationEnabled()
            .withUserScript (String::fromUTF8 (pageScript));
    }
};

class Proc : public AudioProcessor
{
public:
    Proc() : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo())
                                              .withOutput ("Out", AudioChannelSet::stereo())) {}
    ~Proc() override { window.reset(); }

    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override {} // звук проходит без изменений
    bool isBusesLayoutSupported (const BusesLayout& l) const override
    { return l.getMainInputChannelSet() == l.getMainOutputChannelSet(); }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "LyricPad"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    String getText() const { const ScopedLock sl (lock); return text; }
    void setText (const String& t) { const ScopedLock sl (lock); text = t; }
    void getStateInformation (MemoryBlock& m) override
    { auto t = getText(); m.replaceAll (t.toRawUTF8(), t.getNumBytesAsUTF8()); }
    void setStateInformation (const void* d, int n) override
    { setText (String::fromUTF8 ((const char*) d, n)); ++version; }

    void showWindow();
    std::atomic<int> version { 0 };
private:
    CriticalSection lock;
    String text;
    std::unique_ptr<DocumentWindow> window;
};

struct Pad : Component, private Timer
{
    Proc& proc;
    TextEditor editor, query;
    TextButton verse, chorus, bridge, copy, save, smaller, bigger, onTop, find, home;
    Label stats, hint;
    Browser web { Browser::options() };
    int seen = -1, ticks = 0;
    bool dirty = false;
    float size = 18.0f;
    File backup = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("LyricPad")
                    .getChildFile ("autosave-" + Time::getCurrentTime().formatted ("%Y-%m-%d_%H-%M-%S") + ".txt");
    std::unique_ptr<FileChooser> chooser;

    Pad (Proc& p) : proc (p)
    {
        auto button = [this] (TextButton& b, const char* name, std::function<void()> fn)
        { b.setButtonText (ru (name)); b.onClick = fn; addAndMakeVisible (b); };

        button (verse,  "+ Куплет", [this] { add (ru ("\n[Куплет]\n")); });
        button (chorus, "+ Припев", [this] { add (ru ("\n[Припев]\n")); });
        button (bridge, "+ Бридж",  [this] { add (ru ("\n[Бридж]\n")); });
        button (copy, "Копировать", [this] { SystemClipboard::copyTextToClipboard (editor.getText()); });
        button (save, "Сохранить .txt", [this] { saveAs(); });
        button (smaller, "A-", [this] { resizeFont (-2); });
        button (bigger,  "A+", [this] { resizeFont (2); });
        button (onTop, "Поверх всех", [this] { if (auto* w = getTopLevelComponent()) w->setAlwaysOnTop (onTop.getToggleState()); });
        onTop.setClickingTogglesState (true);
        onTop.setToggleState (true, dontSendNotification);
        button (find, "Найти рифмы", [this] { search(); });
        button (home, "Сайт", [this] { web.goToURL ("https://rifme.net/"); });

        editor.setMultiLine (true, true);
        editor.setReturnKeyStartsNewLine (true);
        editor.setTabKeyUsedAsCharacter (true);
        editor.setFont (FontOptions (size));
        editor.setTextToShowWhenEmpty (ru ("Пиши текст трека здесь..."), Colours::grey);
        editor.onTextChange = [this] { proc.setText (editor.getText()); dirty = true; };
        query.setTextToShowWhenEmpty (ru ("Слово (или выдели в тексте)"), Colours::grey);
        query.onReturnKey = [this] { search(); };
        hint.setText (ru ("Клик по слову на сайте — вставить в текст. Shift+клик — открыть ссылку."), dontSendNotification);
        hint.setColour (Label::textColourId, accent.brighter (0.5f));

        for (Component* c : { (Component*) &editor, (Component*) &query, (Component*) &stats, (Component*) &hint, (Component*) &web })
            addAndMakeVisible (c);

        web.onWord = [this] (String w)
        {
            auto before = editor.getText().substring (0, editor.getCaretPosition());
            bool space = before.isNotEmpty() && ! CharacterFunctions::isWhitespace (before.getLastCharacter());
            add ((space ? " " : "") + w);
        };
        web.goToURL ("https://rifme.net/");
        setSize (980, 620);
        startTimer (250);
    }

    ~Pad() override { flush(); }

    void add (const String& s) { editor.insertTextAtCaret (s); editor.grabKeyboardFocus(); }
    void resizeFont (float d) { size = jlimit (12.0f, 36.0f, size + d); editor.applyFontToAllText (FontOptions (size)); }

    void search()
    {
        auto w = query.getText().trim();
        if (w.isEmpty()) w = editor.getHighlightedText().trim();
        if (w.isEmpty()) // слово перед курсором
            w = editor.getText().substring (0, editor.getCaretPosition());
        auto parts = StringArray::fromTokens (w, " \r\n\t.,!?;:()[]\"", "");
        parts.removeEmptyStrings();
        if (parts.isEmpty())
        {
            hint.setText (ru ("Сначала выдели слово или введи его в поле поиска."), dontSendNotification);
            return;
        }
        w = parts[parts.size() - 1];
        hint.setText (ru ("Ищу рифмы: ") + w, dontSendNotification);
        web.evaluateJavascript ("window.lpSearch(" + JSON::toString (var (w), true) + ")");
        query.clear();
    }

    static int syllables (const String& line)
    {
        const auto vowels = ru ("аеёиоуыэюяАЕЁИОУЫЭЮЯaeiouyAEIOUY");
        int n = 0;
        for (auto c : line) if (vowels.containsChar (c)) ++n;
        return n;
    }

    void timerCallback() override
    {
        if (seen != proc.version.load()) { seen = proc.version.load(); editor.setText (proc.getText(), false); }
        auto lines = StringArray::fromLines (editor.getText().substring (0, editor.getCaretPosition()));
        int i = lines.size() - 1;
        stats.setText (ru ("Слогов в строке: ") + String (i >= 0 ? syllables (lines[i]) : 0)
                       + ru ("   |   в предыдущей: ") + String (i > 0 ? syllables (lines[i - 1]) : 0), dontSendNotification);
        if (++ticks % 12 == 0) flush();
    }

    void flush()
    {
        if (! dirty) return;
        backup.getParentDirectory().createDirectory();
        if (backup.replaceWithText (editor.getText())) dirty = false;
    }

    void saveAs()
    {
        chooser = std::make_unique<FileChooser> (ru ("Сохранить текст"), backup.getSiblingFile (ru ("Мой трек.txt")), "*.txt");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
            [this] (const FileChooser& f) { auto r = f.getResult(); if (r != File()) r.replaceWithText (editor.getText()); });
    }

    void paint (Graphics& g) override { g.fillAll (bg); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto right = r.removeFromRight (getWidth() / 2 - 12);
        r.removeFromRight (12);
        auto row = [] (Rectangle<int> a, std::initializer_list<Component*> items)
        {
            const int w = a.getWidth() / (int) items.size();
            for (auto* c : items) c->setBounds (a.removeFromLeft (w).reduced (2, 0));
        };
        row (r.removeFromTop (32), { &verse, &chorus, &bridge, &smaller, &bigger });
        r.removeFromTop (8);
        row (r.removeFromBottom (32), { &copy, &save, &onTop });
        stats.setBounds (r.removeFromBottom (28));
        editor.setBounds (r);
        auto s = right.removeFromTop (32);
        home.setBounds (s.removeFromRight (64));
        find.setBounds (s.removeFromRight (124).reduced (4, 0));
        query.setBounds (s);
        hint.setBounds (right.removeFromTop (28));
        web.setBounds (right);
    }
};

struct Look : LookAndFeel_V4
{
    Look()
    {
        setColour (TextButton::buttonColourId, panel);
        setColour (TextButton::buttonOnColourId, accent);
        setColour (TextButton::textColourOffId, ink);
        setColour (TextEditor::backgroundColourId, panel);
        setColour (TextEditor::textColourId, ink);
        setColour (TextEditor::outlineColourId, Colours::transparentBlack);
        setColour (TextEditor::focusedOutlineColourId, accent);
        setColour (CaretComponent::caretColourId, accent);
        setColour (Label::textColourId, ink);
    }
};

struct FloatWindow : DocumentWindow
{
    Look look;
    FloatWindow (Proc& p) : DocumentWindow ("LyricPad", bg, DocumentWindow::closeButton | DocumentWindow::minimiseButton)
    {
        setLookAndFeel (&look);
        setUsingNativeTitleBar (true);
        setContentOwned (new Pad (p), true);
        setResizable (true, false);
        setResizeLimits (760, 440, 2400, 1600);
        setAlwaysOnTop (true);
        centreWithSize (getWidth(), getHeight());
    }
    ~FloatWindow() override { clearContentComponent(); setLookAndFeel (nullptr); }
    void closeButtonPressed() override { setVisible (false); } // закрывается только крестиком
};

void Proc::showWindow()
{
    if (window == nullptr) window = std::make_unique<FloatWindow> (*this);
    window->setVisible (true);
    window->setMinimised (false);
    window->toFront (true);
}

struct Launcher : AudioProcessorEditor
{
    TextButton open;
    Launcher (Proc& p) : AudioProcessorEditor (p)
    {
        open.setButtonText (ru ("Открыть блокнот"));
        open.onClick = [&p] { p.showWindow(); };
        addAndMakeVisible (open);
        setSize (300, 110);
        p.showWindow();
    }
    void paint (Graphics& g) override { g.fillAll (bg); }
    void resized() override { open.setBounds (getLocalBounds().reduced (30)); }
};

AudioProcessorEditor* Proc::createEditor() { return new Launcher (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Proc(); }
