#pragma once

#include <verity/host/Host.h>

#include <memory>
#include <string>
#include <vector>

struct SDL_Window;
struct SDL_AudioStream;

namespace verity::host {

class SdlHost final : public Host {
public:
    struct Options {
        std::string native_video_driver = "offscreen"; // natively: "offscreen" or "dummy", never a visible window
        std::uint64_t exit_after_ms = 0;               // > 0: ask the window to close after this long
        std::string screenshot_path;                   // the last frame is saved here as a BMP at exit
    };

    explicit SdlHost(const Options& options);
    ~SdlHost() override;
    SdlHost(const SdlHost&) = delete;
    SdlHost& operator=(const SdlHost&) = delete;

    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }
    std::uint64_t frames_presented() const { return frames_presented_; }
    bool SaveFrame(const std::string& path) const;

    std::uint64_t NowMs() override;
    void Sleep(std::uint32_t ms) override;
#if defined(__EMSCRIPTEN__)
    bool WakesForMessages() const override { return true; }
    void WaitForMessage(std::uint32_t ms) override;
    void SleepThenIdle(std::uint32_t ms, std::uint32_t idle_ms) override;
#endif
    std::vector<Event> PollEvents() override;
    std::uint64_t InputKnownMs() override { return input_known_ms_; }
    void Present(const gfx::PixelBuffer& frame, const gfx::Rect& area) override;
    void ReportTiming(const TimingReport& report) override;
    std::string ClipboardText() override;
    void ShowMessage(const std::string& title, const std::string& text) override;
    int AskMessage(const std::string& title, const std::string& text, const std::vector<std::string>& buttons,
                   int default_button, int cancel_button) override;

private:
    Options options_;
    bool ok_ = false;
    std::string error_;
    SDL_Window* window_ = nullptr;
    SDL_AudioStream* audio_ = nullptr;
    std::uint64_t start_ns_ = 0;
    std::uint64_t input_known_ms_ = 0; // see Host::InputKnownMs
#if defined(__EMSCRIPTEN__)
    std::uint64_t awake_ms_ = 0; // when the last sleep ended, or when it should have (NoteWake)
    void Wait(double ms, int for_message, double idle_ms);
    // The frame the page shows on its next animation frame: RGBA bytes, 640 x 480, written in place each Present.
    std::vector<std::uint32_t> rgba_;
    // 16-bit display formats: every raw value's RGBA, built once per format.
    std::vector<std::uint32_t> rgba_of_raw_;
    gfx::PixelFormat rgba_table_format_{};
    std::uint64_t frames_changed_ = 0; // Presents whose picture differed from the one before
#endif
    TimingReport timing_;
    std::unique_ptr<gfx::PixelBuffer> last_frame_;
    std::uint64_t frames_presented_ = 0;
    bool exit_requested_ = false;
};

} // namespace verity::host
