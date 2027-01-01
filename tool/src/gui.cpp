// Windows front end: one window with the cover of the chosen game, two files to choose and one button.
#include "build.h"
#include "crash.h"
#include "iso.h"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
using std::max;
using std::min;
#include <gdiplus.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

namespace gp = Gdiplus;
extern "C" const uint8_t fc_cover_begin[], fc_cover_end[], sc_cover_begin[], sc_cover_end[], third_cover_begin[], third_cover_end[];

// The two fields are the original and the new ISO, or the two original discs. In the second case the new ISOs go to
// the folder of the originals.
struct View {
    const char* code; const wchar_t *tab, *title, *disc, *download; const uint8_t *cover, *coverEnd; const wchar_t *labels[2], *note;
    const wchar_t* outputs[2];
    bool terms;   // has the option of the names
    bool twoDiscs() const { return outputs[1]; }
};
static const View views[] = {
    {"fc", L"FC", L"Trails in the Sky FC", L"PSP \u00B7 US version \u00B7 ULUS10540", L"1.8 GB", fc_cover_begin, fc_cover_end,
     {L"Original ISO (it is never changed)", L"New ISO with voices (about 2.4 GB)"}, nullptr, {L"Trails in the Sky FC (Voice).iso", nullptr}, true},
    {"sc", L"SC", L"Trails in the Sky SC", L"PSP \u00B7 US version \u00B7 NPUH10191, NPUH10197", L"2.6 GB", sc_cover_begin, sc_cover_end,
     {L"Original ISO of disc 1 (it is never changed)", L"Original ISO of disc 2 (it is never changed)"}, L"The new ISOs go to the same folder (about 2.4 GB each).",
     {L"Trails in the Sky SC - Disc 1 (Voice).iso", L"Trails in the Sky SC - Disc 2 (Voice).iso"}, true},
    {"3rd", L"3rd", L"Trails in the Sky the 3rd", L"PSP \u00B7 Japanese version \u00B7 ULJM05353", L"1.5 GB", third_cover_begin, third_cover_end,
     {L"ISO with the English patch already applied (it is never changed)", L"New ISO with voices (about 2.4 GB)"}, L"The patch is not included. The Japanese ISO works too.",
     {L"Trails in the Sky the 3rd (Voice).iso", nullptr}, false},
};
static constexpr int kViews = 3;
static int current;
static const View& view() { return views[current]; }

enum { kIso = 100, kOutput, kBrowseIso, kBrowseOutput, kUsePc, kNewTerms, kStart, kTab };
enum { WM_STAGE = WM_APP + 1, WM_FINISHED };

static constexpr int kWidth = 760, kHeight = 464, kLeft = 272, kInner = 464;
static const COLORREF kField = RGB(22, 28, 44), kText = RGB(240, 243, 250);
static const gp::Color kSoft(255, 172, 182, 204), kWhite(255, 240, 243, 250), kAccent(255, 74, 144, 226), kAccentHot(255, 98, 165, 242);

static HWND window, edits[2], buttons[5], tabs[kViews];   // the last button is the main one
static HFONT font;
static HBRUSH fieldBrush;
static std::unique_ptr<gp::Image> cover;
static std::unique_ptr<gp::Bitmap> scene;   // everything that does not change, already drawn
static fs::path pcGames[kViews];
static const fs::path& pcGame() { return pcGames[current]; }
static std::wstring fields[kViews][2];
static bool usePc = true, newTerms = true;
static HWND hot;
static std::thread job;
static std::atomic<bool> running{false}, cancel{false};
static std::mutex lock;
static std::wstring stageText;
static double fraction;
static int dpi = 96;
static int px(int v) { return MulDiv(v, dpi, 96); }

static std::wstring wide(const std::string& s) {
    std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
    return w;
}
static std::wstring text(HWND h) {
    std::wstring s(size_t(GetWindowTextLengthW(h)) + 1, 0);
    s.resize(size_t(GetWindowTextW(h, s.data(), int(s.size()))));
    return s;
}

// ---------------------------------------------------------------- drawing

static std::unique_ptr<gp::Image> loadImage(const uint8_t* data, size_t size) {
    IStream* s = size ? SHCreateMemStream(data, UINT(size)) : nullptr;
    if (!s) return nullptr;
    std::unique_ptr<gp::Image> i(gp::Image::FromStream(s));
    s->Release();
    if (!i || i->GetLastStatus() != gp::Ok) return nullptr;
    // Copy, so that the stream is not needed any more.
    auto b = std::make_unique<gp::Bitmap>(int(i->GetWidth()), int(i->GetHeight()), PixelFormat32bppARGB);
    gp::Graphics g(b.get());
    g.DrawImage(i.get(), 0, 0, int(i->GetWidth()), int(i->GetHeight()));
    return b;
}

static void roundRect(gp::GraphicsPath& p, gp::RectF r, float d) {
    p.AddArc(r.X, r.Y, d, d, 180, 90);
    p.AddArc(r.GetRight() - d, r.Y, d, d, 270, 90);
    p.AddArc(r.GetRight() - d, r.GetBottom() - d, d, d, 0, 90);
    p.AddArc(r.X, r.GetBottom() - d, d, d, 90, 90);
    p.CloseFigure();
}
static gp::RectF rect(int x, int y, int w, int h) { return {float(px(x)), float(px(y)), float(px(w)), float(px(h))}; }

static void write(gp::Graphics& g, const std::wstring& s, gp::RectF r, float size, gp::Color color, int style = gp::FontStyleRegular, bool center = false) {
    static const wchar_t* face = [] { const gp::FontFamily f(L"Segoe UI"); return f.IsAvailable() ? L"Segoe UI" : L"Tahoma"; }();
    const gp::Font f(face, size * float(dpi) / 96, style, gp::UnitPixel);
    const gp::SolidBrush b(color);
    gp::StringFormat format(gp::StringFormatFlagsNoWrap);
    format.SetLineAlignment(gp::StringAlignmentCenter);
    format.SetTrimming(gp::StringTrimmingEllipsisCharacter);
    if (center) format.SetAlignment(gp::StringAlignmentCenter);
    g.DrawString(s.c_str(), -1, &f, r, &format, &b);
}

// Fill the area with the picture, cutting what does not fit.
static void fillWith(gp::Graphics& g, gp::Image& i, gp::RectF r) {
    const float w = float(i.GetWidth()), h = float(i.GetHeight()), scale = max(r.Width / w, r.Height / h);
    const float sw = r.Width / scale, sh = r.Height / scale;
    g.DrawImage(&i, r, (w - sw) / 2, (h - sh) / 2, sw, sh, gp::UnitPixel);
}

// The background is the cover, small and blurred, then enlarged.
static constexpr int kSmallW = kWidth / 8, kSmallH = kHeight / 8;
static void blur(gp::Bitmap& b) {
    gp::BitmapData d; const gp::Rect area(0, 0, kSmallW, kSmallH);
    if (b.LockBits(&area, gp::ImageLockModeRead | gp::ImageLockModeWrite, PixelFormat32bppRGB, &d) != gp::Ok) return;
    auto* data = static_cast<uint8_t*>(d.Scan0);
    auto line = [&](uint8_t* p, int step, int n) {
        constexpr int radius = 5;
        std::vector<int> old(static_cast<size_t>(n));
        for (int c = 0; c < 3; c++) {
            for (int i = 0; i < n; i++) old[size_t(i)] = p[i * step + c];
            for (int i = 0; i < n; i++) {
                int sum = 0;
                for (int k = -radius; k <= radius; k++) sum += old[size_t(std::clamp(i + k, 0, n - 1))];
                p[i * step + c] = uint8_t(sum / (2 * radius + 1));
            }
        }
    };
    for (int pass = 0; pass < 3; pass++) {
        for (int y = 0; y < kSmallH; y++) line(data + y * d.Stride, 4, kSmallW);
        for (int x = 0; x < kSmallW; x++) line(data + 4 * x, d.Stride, kSmallH);
    }
    b.UnlockBits(&d);
}

// Room for the note.
static int shift() { return view().note ? 20 : 0; }

static void drawScene() {
    const int w = px(kWidth), h = px(kHeight);
    scene = std::make_unique<gp::Bitmap>(w, h, PixelFormat32bppPARGB);
    gp::Graphics g(scene.get());
    g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
    g.SetInterpolationMode(gp::InterpolationModeHighQualityBicubic);
    g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
    const gp::RectF all(0, 0, float(w), float(h));
    const gp::LinearGradientBrush base(all, gp::Color(255, 26, 44, 82), gp::Color(255, 12, 16, 30), 60.0f);
    g.FillRectangle(&base, all);
    if (cover) {
        gp::Bitmap small(kSmallW, kSmallH, PixelFormat32bppRGB);
        { gp::Graphics s(&small); s.SetInterpolationMode(gp::InterpolationModeHighQualityBilinear); fillWith(s, *cover, {0, 0, kSmallW, kSmallH}); }
        blur(small);
        gp::ImageAttributes wrap;
        wrap.SetWrapMode(gp::WrapModeTileFlipXY);
        g.DrawImage(&small, all, 0, 0, kSmallW, kSmallH, gp::UnitPixel, &wrap);
        const gp::LinearGradientBrush shade(all, gp::Color(150, 8, 12, 24), gp::Color(215, 8, 12, 24), 0.0f);
        g.FillRectangle(&shade, all);
    }

    // PSP covers are about 104 x 177 mm.
    const gp::RectF card = rect(28, 48, 216, 368);
    for (int i = 8; i > 0; i--) {
        gp::GraphicsPath p; roundRect(p, {card.X - float(i), card.Y - float(i) + 4, card.Width + 2.0f * float(i), card.Height + 2.0f * float(i)}, float(px(14)));
        const gp::SolidBrush b(gp::Color(14, 0, 0, 0)); g.FillPath(&b, &p);
    }
    gp::GraphicsPath p; roundRect(p, card, float(px(10)));
    if (cover) {
        g.SetClip(&p);
        fillWith(g, *cover, card);
        g.ResetClip();
    } else {
        const gp::LinearGradientBrush b(card, gp::Color(255, 58, 104, 172), gp::Color(255, 24, 38, 74), 70.0f);
        g.FillPath(&b, &p);
        write(g, L"Trails in the Sky", rect(28, 200, 216, 30), 20, kWhite, gp::FontStyleBold, true);
        write(g, view().tab, rect(28, 230, 216, 26), 17, kSoft, gp::FontStyleRegular, true);
    }
    const gp::Pen edge(gp::Color(60, 255, 255, 255), 1); g.DrawPath(&edge, &p);

    write(g, L"THE LEGEND OF HEROES", rect(kLeft, 26, kInner, 18), 11.5f, kSoft, gp::FontStyleBold);
    write(g, view().title, rect(kLeft - 2, 42, kInner, 40), 28, kWhite, gp::FontStyleBold);
    write(g, L"Japanese voices", rect(kLeft, 82, kInner, 20), 15, gp::Color(255, 140, 190, 255));
    write(g, view().disc, rect(kLeft, 102, kInner, 18), 12, kSoft);
    write(g, view().labels[0], rect(kLeft, 138, kInner, 18), 12.5f, kWhite);
    write(g, view().labels[1], rect(kLeft, 200, kInner, 18), 12.5f, kWhite);
    const gp::SolidBrush field(gp::Color(255, GetRValue(kField), GetGValue(kField), GetBValue(kField)));
    const gp::Pen line(gp::Color(70, 255, 255, 255), 1);
    for (int y : {158, 220}) { gp::GraphicsPath f; roundRect(f, rect(kLeft, y, 366, 30), float(px(8))); g.FillPath(&field, &f); g.DrawPath(&line, &f); }
    if (view().note) write(g, view().note, rect(kLeft, 258, kInner, 20), 12.5f, kSoft);
    if (pcGame().empty()) write(g, std::wstring(L"The voices (") + view().download + L") will be downloaded from the Internet Archive.", rect(kLeft, 262 + shift(), kInner, 22), 12.5f, kSoft);
}

static void paint(HDC dc) {
    gp::Bitmap frame(px(kWidth), px(kHeight), PixelFormat32bppPARGB);
    {
        gp::Graphics g(&frame);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
        g.DrawImage(scene.get(), 0, 0, px(kWidth), px(kHeight));
        std::lock_guard<std::mutex> l(lock);
        if (!stageText.empty()) {
            write(g, stageText, rect(kLeft, 390, kInner - 50, 20), 12.5f, kSoft);
            write(g, std::to_wstring(int(fraction * 100)) + L"%", rect(kLeft + kInner - 50, 390, 50, 20), 12.5f, kWhite, gp::FontStyleBold, true);
            const gp::SolidBrush back(gp::Color(70, 255, 255, 255)), fill(kAccent);
            gp::GraphicsPath a; roundRect(a, rect(kLeft, 414, kInner, 8), float(px(8))); g.FillPath(&back, &a);
            const float w = float(px(kInner)) * float(fraction);
            if (w >= float(px(8))) { gp::GraphicsPath b; roundRect(b, {float(px(kLeft)), float(px(414)), w, float(px(8))}, float(px(8))); g.FillPath(&fill, &b); }
        }
    }
    gp::Graphics out(dc);
    out.DrawImage(&frame, 0, 0, px(kWidth), px(kHeight));
}

static void drawButton(const DRAWITEMSTRUCT& d) {
    const int w = d.rcItem.right, h = d.rcItem.bottom;
    POINT at{0, 0}; MapWindowPoints(d.hwndItem, window, &at, 1);
    gp::Bitmap frame(w, h, PixelFormat32bppPARGB);
    {
        gp::Graphics g(&frame);
        g.SetSmoothingMode(gp::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(gp::TextRenderingHintAntiAlias);
        g.DrawImage(scene.get(), gp::RectF(0, 0, float(w), float(h)), float(at.x), float(at.y), float(w), float(h), gp::UnitPixel);
        const bool off = d.itemState & ODS_DISABLED, over = hot == d.hwndItem && !off, focus = d.itemState & ODS_FOCUS && !(d.itemState & ODS_NOFOCUSRECT);
        const gp::RectF r(0.5f, 0.5f, float(w) - 1.5f, float(h) - 1.5f);
        const std::wstring label = text(d.hwndItem);
        if (d.CtlID == kUsePc || d.CtlID == kNewTerms) {
            const bool ticked = d.CtlID == kUsePc ? usePc : newTerms;
            const float s = float(px(16)), y = (float(h) - s) / 2;
            gp::GraphicsPath p; roundRect(p, {0.5f, y, s, s}, float(px(5)));
            const gp::SolidBrush b(ticked ? kAccent : gp::Color(255, GetRValue(kField), GetGValue(kField), GetBValue(kField)));
            const gp::Pen e(focus || over ? kWhite : gp::Color(110, 255, 255, 255), 1);
            g.FillPath(&b, &p); g.DrawPath(&e, &p);
            if (ticked) {
                const gp::Pen tick(kWhite, float(px(2)));
                const gp::PointF t[3] = {{s * 0.24f, y + s * 0.52f}, {s * 0.44f, y + s * 0.72f}, {s * 0.78f, y + s * 0.30f}};
                g.DrawLines(&tick, t, 3);
            }
            write(g, label, {s + float(px(8)), 0, float(w) - s - float(px(8)), float(h)}, 12.5f, off ? kSoft : kWhite);
        } else {
            const bool main = d.CtlID == kStart, chosen = d.CtlID == UINT(kTab + current);
            gp::GraphicsPath p; roundRect(p, r, float(px(8)));
            const gp::SolidBrush b((main && !running) || chosen ? (over ? kAccentHot : kAccent) : over ? gp::Color(90, 255, 255, 255) : gp::Color(45, 255, 255, 255));
            g.FillPath(&b, &p);
            const gp::Pen e(focus ? kWhite : gp::Color(80, 255, 255, 255), 1); g.DrawPath(&e, &p);
            write(g, label, {0, 0, float(w), float(h)}, main ? 15.0f : 12.5f, off ? kSoft : kWhite, main || chosen ? gp::FontStyleBold : gp::FontStyleRegular, true);
        }
    }
    gp::Graphics out(d.hDC);
    out.DrawImage(&frame, 0, 0, w, h);
}

// ---------------------------------------------------------------- actions

static std::wstring browse(bool save) {
    IFileDialog* d = nullptr;
    if (FAILED(CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d)))) return L"";
    DWORD flags; d->GetOptions(&flags);
    d->SetOptions(flags | FOS_FORCEFILESYSTEM);
    const COMDLG_FILTERSPEC filter[] = {{L"PSP disc image", L"*.iso"}};
    d->SetFileTypes(1, filter);
    d->SetDefaultExtension(L"iso");
    if (save) d->SetFileName(view().outputs[0]);
    std::wstring out; IShellItem* item = nullptr; PWSTR path = nullptr;
    if (SUCCEEDED(d->Show(window)) && SUCCEEDED(d->GetResult(&item))) {
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) { out = path; CoTaskMemFree(path); }
        item->Release();
    }
    d->Release();
    return out;
}

static std::wstring stageName(const std::string& s) {
    if (s == "check") return L"Checking your files...";
    if (s.rfind("download ", 0) == 0) return L"Downloading the voices: " + wide(s.substr(9));
    if (s == "download") return L"Downloading the voices...";
    if (s == "connect") return L"Connection lost. Trying again...";
    if (s == "copy") return L"Copying the disc image...";
    if (s == "battle") return L"Adding the Japanese battle voices...";
    if (s == "terms") return L"Updating the names and terms...";
    if (s == "voices") return L"Converting the dialogue voices...";
    return L"Done";
}

static const wchar_t* startLabel() { return view().twoDiscs() ? L"Create the voiced ISOs" : L"Create the voiced ISO"; }

static void enable(bool on) {
    for (HWND e : edits) EnableWindow(e, on);
    for (HWND b : buttons) if (b && b != buttons[4]) EnableWindow(b, on);
    for (HWND b : tabs) { EnableWindow(b, on); InvalidateRect(b, nullptr, FALSE); }
    SetWindowTextW(buttons[4], on ? startLabel() : L"Cancel");
    for (HWND b : buttons) if (b) InvalidateRect(b, nullptr, FALSE);
}

// Go to a game: its cover, texts and fields.
static void show(int index) {
    for (int i = 0; i < 2; i++) fields[current][i] = text(edits[i]);
    current = index;
    cover = loadImage(view().cover, size_t(view().coverEnd - view().cover));
    drawScene();
    for (int i = 0; i < 2; i++) SetWindowTextW(edits[i], fields[current][i].c_str());
    SetWindowPos(buttons[2], nullptr, px(kLeft), px(262 + shift()), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    SetWindowPos(buttons[3], nullptr, px(kLeft), px(288 + shift()), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    SetWindowPos(buttons[4], nullptr, px(kLeft), px(318 + shift() - (view().terms ? 0 : 20)), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(buttons[2], pcGame().empty() ? SW_HIDE : SW_SHOW);
    ShowWindow(buttons[3], view().terms ? SW_SHOW : SW_HIDE);
    SetWindowTextW(buttons[4], startLabel());
    { std::lock_guard<std::mutex> l(lock); stageText.clear(); fraction = 0; }
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

// Put a chosen image in its place: the right game, the right disc, and the other disc when it is in the same folder.
static void choose(const fs::path& iso, int field) {
    Disc d{};
    try { d = identify(iso); } catch (const std::exception& e) { MessageBoxW(window, wide(e.what()).c_str(), L"Trails Voice", MB_ICONWARNING); return; }
    for (int i = 0; i < kViews; i++) if (!strcmp(views[i].code, d.game->code) && i != current) { show(i); field = 0; }
    if (!view().twoDiscs()) {
        SetWindowTextW(edits[field], iso.c_str());
        if (text(edits[1]).empty()) SetWindowTextW(edits[1], (iso.parent_path() / view().outputs[0]).c_str());
        return;
    }
    SetWindowTextW(edits[d.index], iso.c_str());
    if (!text(edits[1 - d.index]).empty()) return;
    std::error_code ec; int looked = 0;
    for (const auto& e : fs::directory_iterator(iso.parent_path(), ec)) {
        if (_wcsicmp(e.path().extension().c_str(), L".iso") || e.path().filename() == view().outputs[1 - d.index] || looked++ > 100) continue;
        try {
            const Disc other = identify(e.path());
            if (other.game == d.game && other.index != d.index) { SetWindowTextW(edits[other.index], e.path().c_str()); return; }
        } catch (const std::exception&) {}
    }
}

static void begin() {
    std::vector<Options> work;
    const std::wstring a = text(edits[0]), b = text(edits[1]);
    if (view().twoDiscs()) {
        for (int i = 0; i < 2; i++) {
            Options o; o.iso = i ? b : a;
            if (o.iso.empty()) continue;
            o.output = o.iso.parent_path() / view().outputs[i];
            work.push_back(o);
        }
        if (work.size() == 1 && MessageBoxW(window, L"Only one disc was chosen. The game needs both.\n\nContinue with this one?", L"Trails Voice", MB_ICONQUESTION | MB_YESNO) != IDYES) return;
    } else if (!a.empty() && !b.empty()) {
        Options o; o.iso = a; o.output = b; work.push_back(o);
    }
    if (work.empty()) {
        MessageBoxW(window, view().twoDiscs() ? L"Choose the original ISOs first." : L"Choose the original ISO and the new ISO first.", L"Trails Voice", MB_ICONINFORMATION);
        return;
    }
    wchar_t self[32768];
    GetModuleFileNameW(nullptr, self, 32768);
    const fs::path here = fs::path(self).parent_path(), archive = here / (std::string(view().code) + ".7z");
    for (auto& o : work) {
        o.newTerms = newTerms; o.downloads = here; o.keepDownloads = &o != &work.back();
        // Files downloaded by hand can be placed next to the program.
        if (!pcGame().empty() && usePc) o.voices = pcGame();
        else if (fs::exists(archive)) o.voices = archive;
    }
    if (job.joinable()) job.join();
    running = true; cancel = false; enable(false);
    job = std::thread([work] {
        auto* message = new std::wstring; bool ok = false;
        try {
            size_t lines = 0;
            for (size_t i = 0; i < work.size(); i++) {
                const std::wstring part = work.size() > 1 ? L"Disc " + std::to_wstring(i + 1) + L": " : L"";
                lines = max(lines, build(work[i], [part](const std::string& s, double f) {
                    { std::lock_guard<std::mutex> l(lock); stageText = part + stageName(s); if (f >= 0) fraction = f; }
                    PostMessageW(window, WM_STAGE, 0, 0);
                    return !cancel;
                }).lines);
            }
            ok = true;
            *message = work.size() > 1 ? L"The voiced ISOs are ready, in the same folder as the original ones." : L"The voiced ISO is ready.\n\n" + std::to_wstring(lines) + L" lines now have a voice.";
        } catch (const std::exception& e) { *message = wide(e.what()); }
        PostMessageW(window, WM_FINISHED, ok, LPARAM(message));
    });
}

static void repaintProgress() {
    const RECT r{px(kLeft), px(388), px(kLeft + kInner), px(426)};
    InvalidateRect(window, &r, FALSE);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND: {
        const int id = LOWORD(w);
        if (HIWORD(w) != BN_CLICKED) break;
        if (id == kBrowseIso || id == kBrowseOutput) {
            const bool save = id == kBrowseOutput && !view().twoDiscs();
            const std::wstring p = browse(save);
            if (p.empty()) return 0;
            if (save) SetWindowTextW(edits[1], p.c_str()); else choose(p, 0);
        } else if (id == kUsePc) {
            usePc = !usePc; InvalidateRect(buttons[2], nullptr, FALSE);
        } else if (id == kNewTerms) {
            newTerms = !newTerms; InvalidateRect(buttons[3], nullptr, FALSE);
        } else if (id >= kTab && id < kTab + kViews) {
            if (id - kTab != current) show(id - kTab);
        } else if (id == kStart) {
            if (running) { cancel = true; EnableWindow(buttons[4], FALSE); } else begin();
        }
        return 0;
    }
    case WM_DRAWITEM: drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(l)); return TRUE;
    case WM_SETCURSOR: {
        // Highlight the button under the pointer.
        const HWND over = HWND(w) != h && GetDlgCtrlID(HWND(w)) >= kBrowseIso ? HWND(w) : nullptr;
        if (over != hot) { if (hot) InvalidateRect(hot, nullptr, FALSE); hot = over; if (hot) InvalidateRect(hot, nullptr, FALSE); }
        if (over) { SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649))); return TRUE; }
        break;
    }
    case WM_STAGE: repaintProgress(); return 0;
    case WM_FINISHED: {
        std::unique_ptr<std::wstring> message(reinterpret_cast<std::wstring*>(l));
        running = false; EnableWindow(buttons[4], TRUE); enable(true);
        { std::lock_guard<std::mutex> g(lock); if (!w) stageText.clear(); fraction = w ? 1 : 0; }
        repaintProgress();
        MessageBoxW(h, cancel && !w ? L"Cancelled. The original files were not changed." : message->c_str(), L"Trails Voice", w ? MB_ICONINFORMATION : MB_ICONWARNING);
        return 0;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC:   // disabled edit boxes
        SetTextColor(HDC(w), m == WM_CTLCOLOREDIT ? kText : RGB(172, 182, 204));
        SetBkColor(HDC(w), kField);
        return LRESULT(fieldBrush);
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { PAINTSTRUCT p; paint(BeginPaint(h, &p)); EndPaint(h, &p); return 0; }
    case WM_CLOSE:
        if (running) { cancel = true; return 0; }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static HWND make(const wchar_t* type, const wchar_t* label, DWORD style, int x, int y, int w, int h, int id) {
    HWND c = CreateWindowExW(0, type, label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | style, px(x), px(y), px(w), px(h), window, HMENU(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, WPARAM(font), TRUE);
    return c;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    reportCrashes();
    SetProcessDPIAware();
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    gp::GdiplusStartupInput input; ULONG_PTR token;
    if (gp::GdiplusStartup(&token, &input, nullptr) != gp::Ok) return 1;
    if (HDC dc = GetDC(nullptr)) { dpi = GetDeviceCaps(dc, LOGPIXELSX); ReleaseDC(nullptr, dc); }
    font = CreateFontW(-px(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    fieldBrush = CreateSolidBrush(kField);
    for (int i = 0; i < kViews; i++) pcGames[i] = findPcGame(findGame(views[i].code));
    cover = loadImage(view().cover, size_t(view().coverEnd - view().cover));
    drawScene();

    WNDCLASSW c{}; c.lpfnWndProc = proc; c.hInstance = instance; c.lpszClassName = L"TrailsVoice";
    c.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassW(&c);
    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
    RECT r{0, 0, px(kWidth), px(kHeight)};
    AdjustWindowRect(&r, style, FALSE);
    window = CreateWindowW(c.lpszClassName, L"Trails in the Sky PSP Voice", style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, nullptr, nullptr, instance, nullptr);

    edits[0] = make(L"EDIT", L"", ES_AUTOHSCROLL, kLeft + 9, 164, 348, 19, kIso);
    buttons[0] = make(L"BUTTON", L"Browse...", BS_OWNERDRAW, kLeft + 376, 158, 88, 31, kBrowseIso);
    edits[1] = make(L"EDIT", L"", ES_AUTOHSCROLL, kLeft + 9, 226, 348, 19, kOutput);
    buttons[1] = make(L"BUTTON", L"Browse...", BS_OWNERDRAW, kLeft + 376, 220, 88, 31, kBrowseOutput);
    buttons[2] = make(L"BUTTON", L"Use the voices of the PC version on this computer (no download)", BS_OWNERDRAW, kLeft, 262, kInner, 22, kUsePc);
    buttons[3] = make(L"BUTTON", L"Use the names of the PC version (Zin, Sept-Terrion...)", BS_OWNERDRAW, kLeft, 288, kInner, 22, kNewTerms);
    buttons[4] = make(L"BUTTON", L"Create the voiced ISO", BS_OWNERDRAW, kLeft, 318, kInner, 42, kStart);

    for (int i = 0; i < kViews; i++) tabs[i] = make(L"BUTTON", views[i].tab, BS_OWNERDRAW, kLeft + kInner - 52 * (kViews - i) + 6, 18, 46, 26, kTab + i);
    if (pcGame().empty()) ShowWindow(buttons[2], SW_HIDE);

    ShowWindow(window, showCommand);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(window, &msg)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    if (job.joinable()) job.join();
    scene.reset(); cover.reset();
    gp::GdiplusShutdown(token);
    CoUninitialize();
    return 0;
}
