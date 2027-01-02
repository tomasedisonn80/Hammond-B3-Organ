#include "MidiDevice.h"
#include "MidiInput.h"
#include "hammond/FactoryPresets.h"
#include "hammond/Playability.h"
#include "hammond/ProductionEngine.h"
#include "hammond/ProductionParams.h"
#include "hammond/Profile.h"
#include "hammond/ui/ConsoleEditor.h"
#include "hammond/ui/SoftwareSurface.h"
#include "EmbeddedProfile.h"

#include <SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace hammond;
using namespace hammond::ui;

struct AudioBridge {
    ProductionEngine engine{};
    std::mutex mutex{};
    std::vector<Event> pending_events{};
    ProductionControls controls{};
    bool controls_dirty{false};
    std::atomic<bool> audio_running{false};
    LiveTelemetry live{};
    std::array<float, kHardMaxBlockFrames> left{};
    std::array<float, kHardMaxBlockFrames> right{};

    // MIDI: the audio callback is the only consumer, so keys sound in the next
    // block. Controllers are handed to the UI thread, which owns the settings.
    hammond::standalone::MidiInbox midi{};
    LiveKeys keys{};
    std::array<std::array<std::uint8_t, 3>, 256> controllers{};
    std::atomic<std::uint32_t> controller_write{0};
    std::atomic<std::uint32_t> controller_read{0};

    AudioBridge() { pending_events.reserve(kMaxEventsPerBlock); }

    void queue_event(const Event& ev) {
        std::lock_guard<std::mutex> lock(mutex);
        if (pending_events.size() < kMaxEventsPerBlock) {
            pending_events.push_back(ev);
        }
    }

    void set_controls(const ProductionControls& next) {
        std::lock_guard<std::mutex> lock(mutex);
        controls = next;
        controls_dirty = true;
    }

    LiveTelemetry read_live() {
        std::lock_guard<std::mutex> lock(mutex);
        return live;
    }
};

void SDLCALL sdl_audio_callback(void* userdata, Uint8* stream, int len) {
    auto* bridge = static_cast<AudioBridge*>(userdata);
    auto* out = reinterpret_cast<float*>(stream);
    const auto frames = static_cast<std::uint32_t>(len / static_cast<int>(sizeof(float) * 2));
    if (!bridge || frames == 0 || frames > kHardMaxBlockFrames) {
        std::fill_n(out, static_cast<std::size_t>(frames) * 2U, 0.0F);
        return;
    }

    std::array<Event, kMaxEventsPerBlock> local_events{};
    std::size_t ev_count = 0;
    // Never wait for the UI thread: a missed block is picked up by the next one.
    if (std::unique_lock<std::mutex> lock(bridge->mutex, std::try_to_lock); lock.owns_lock()) {
        if (bridge->controls_dirty) {
            (void)bridge->engine.restore_production_controls(bridge->controls);
            bridge->controls_dirty = false;
        }
        ev_count = std::min(bridge->pending_events.size(), local_events.size());
        for (std::size_t i = 0; i < ev_count; ++i) {
            local_events[i] = bridge->pending_events[i];
        }
        bridge->pending_events.clear();
    }
    hammond::standalone::MidiPacket packet{};
    for (int budget = 0; budget < 256 && ev_count < local_events.size() &&
                         bridge->midi.pop(packet); ++budget) {
        const unsigned family = packet.bytes[0] & 0xF0U;
        const bool program = packet.size == 2 && family == 0xC0U;
        if (packet.size != 3 && !program) continue;
        Event note{};
        if (!program && bridge->keys.translate(packet.bytes, bridge->engine.extended_settings(), note)) {
            local_events[ev_count++] = note;
            while (ev_count < local_events.size() && bridge->keys.next_release(note)) {
                local_events[ev_count++] = note;
            }
        } else if (program || family == 0xB0U) {
            const auto write = bridge->controller_write.load(std::memory_order_relaxed);
            if (write - bridge->controller_read.load(std::memory_order_acquire) <
                bridge->controllers.size()) {
                bridge->controllers[write % bridge->controllers.size()] = packet.bytes;
                bridge->controller_write.store(write + 1, std::memory_order_release);
            }
        }
    }

    const auto res = bridge->engine.process_stereo(
        frames,
        std::span<float>(bridge->left.data(), frames),
        std::span<float>(bridge->right.data(), frames),
        std::span<const Event>(local_events.data(), ev_count));

    if (res.status == Status::Ok) {
        for (std::uint32_t i = 0; i < frames; ++i) {
            out[i * 2U + 0U] = bridge->left[i];
            out[i * 2U + 1U] = bridge->right[i];
        }
        if (std::unique_lock<std::mutex> lock(bridge->mutex, std::try_to_lock); lock.owns_lock()) {
            bridge->live.rotor = bridge->engine.telemetry();
            bridge->live.keys = held_keys(bridge->engine.dry_engine());
            ++bridge->live.blocks;
        }
    } else {
        std::fill_n(out, static_cast<std::size_t>(frames) * 2U, 0.0F);
    }
}

int keycode_to_midi(SDL_Keycode key) noexcept {
    switch (key) {
    case SDLK_z: return 48;
    case SDLK_s: return 49;
    case SDLK_x: return 50;
    case SDLK_d: return 51;
    case SDLK_c: return 52;
    case SDLK_v: return 53;
    case SDLK_g: return 54;
    case SDLK_b: return 55;
    case SDLK_h: return 56;
    case SDLK_n: return 57;
    case SDLK_j: return 58;
    case SDLK_m: return 59;
    case SDLK_q: return 60;
    case SDLK_2: return 61;
    case SDLK_w: return 62;
    case SDLK_3: return 63;
    case SDLK_e: return 64;
    case SDLK_r: return 65;
    case SDLK_5: return 66;
    case SDLK_t: return 67;
    case SDLK_6: return 68;
    case SDLK_y: return 69;
    case SDLK_7: return 70;
    case SDLK_u: return 71;
    case SDLK_i: return 72;
    default: return -1;
    }
}

} // namespace

int main(int argc, char** argv) {
    int width = 1280;
    int height = 800;
    EditorTab screen = EditorTab::Play;
    std::size_t initial_preset = 0;
    std::string screenshot_path;
    bool headless_smoke = false;
    bool preset_requested = false;
    std::string midi_port;
    std::string audio_name;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg(argv[i]);
        if (arg == "--midi-port" && i + 1 < argc) {
            midi_port = argv[++i];
        } else if (arg == "--audio-device" && i + 1 < argc) {
            audio_name = argv[++i];
        } else if (arg == "--list-devices") {
            std::vector<std::string> ports;
            std::string err;
            if (hammond::standalone::MidiDevice::enumerate_input_ports(ports, err)) {
                for (const auto& port : ports) std::cout << "midi: " << port << '\n';
            } else {
                std::cout << "midi unavailable: " << err << '\n';
            }
            if (SDL_Init(SDL_INIT_AUDIO) == 0) {
                for (int d = 0; d < SDL_GetNumAudioDevices(0); ++d) {
                    std::cout << "audio: " << SDL_GetAudioDeviceName(d, 0) << '\n';
                }
                SDL_Quit();
            }
            return EXIT_SUCCESS;
        } else if (arg == "--preset" && i + 1 < argc) {
            preset_requested = true;
            initial_preset = static_cast<std::size_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--screenshot" && i + 1 < argc) {
            screenshot_path = argv[++i];
        } else if (arg == "--screen" && i + 1 < argc) { // With --screenshot: which page.
            const std::string_view page(argv[++i]);
            screen = page == "leslie" ? EditorTab::RotaryFx : page == "setup" ? EditorTab::SetupMidi
                   : page == "presets" ? EditorTab::Presets : EditorTab::Play;
        } else if (arg == "--retina") { // Twice the pixels, as on a high-density display.
            width = 2560;
            height = 1600;
        } else if (arg == "--headless-smoke") {
            headless_smoke = true;
        }
    }

    RuntimeProfile profile{};
    {
        std::istringstream in{std::string(hammond::vst3::kEmbeddedProfileText)};
        std::string err;
        if (!load_runtime_profile(in, profile, err)) {
            std::cerr << "Failed to load embedded B-3 profile: " << err << '\n';
            return EXIT_FAILURE;
        }
    }

    AudioBridge bridge{};
    if (bridge.engine.prepare(profile, {48000.0, 512, 1, 0}) != Status::Ok) {
        std::cerr << "Failed to prepare ProductionEngine\n";
        return EXIT_FAILURE;
    }

    FactoryPreset preset{};
    if (!factory_preset_by_index(initial_preset, preset)) {
        (void)factory_preset_by_index(0, preset);
        initial_preset = 0;
    }
    ProductionControls controls = preset.controls;
    const std::string data_dir = headless_smoke || !screenshot_path.empty()
        ? std::string{} : user_data_directory();
    const std::string session_file = data_dir.empty() ? std::string{} : data_dir + "/last-session.b3preset";
    const std::string map_file = data_dir.empty() ? std::string{} : data_dir + "/midi-map.txt";
    // Restore the sound that was playing at the last exit.
    if (!preset_requested && !session_file.empty()) {
        (void)read_controls_file(session_file, controls);
    }
    ControllerMap controller_map{};
    if (!map_file.empty()) controller_map.parse(read_text_file(map_file));
    bridge.set_controls(controls);
    (void)bridge.engine.restore_production_controls(controls);

    ConsoleEditor editor{};
    editor.set_active_preset(initial_preset);
    editor.set_user_presets(list_user_presets(data_dir));
    editor.set_state(controls, bridge.engine.telemetry());

    if (headless_smoke || !screenshot_path.empty()) {
        SoftwareSurface surface{};
        surface.resize(width, height);
        editor.set_tab(screen);
        editor.render(surface);
        if (!screenshot_path.empty()) {
            std::string err;
            if (!surface.save_bmp(screenshot_path, err)) {
                std::cerr << "Screenshot save failed: " << err << '\n';
                return EXIT_FAILURE;
            }
        }
        std::cout << "hammond_b3_studio headless ok: preset=" << preset.name << '\n';
        return EXIT_SUCCESS;
    }

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        std::cerr << "SDL_Init failed: " << SDL_GetError() << '\n';
        return EXIT_FAILURE;
    }

    SDL_Window* window = SDL_CreateWindow(
        "Hammond B-3 Studio — AO-28 & Leslie 122/147",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height,
        SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC) : nullptr;
    if (!renderer && window) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!window || !renderer) {
        std::cerr << "Unable to create window/renderer: " << SDL_GetError() << '\n';
        SDL_Quit();
        return EXIT_FAILURE;
    }

    SDL_AudioSpec desired{};
    desired.freq = 48000;
    desired.format = AUDIO_F32SYS;
    desired.channels = 2;
    desired.samples = 256;
    desired.callback = sdl_audio_callback;
    desired.userdata = &bridge;
    SDL_AudioSpec obtained{};
    SDL_AudioDeviceID audio_dev = SDL_OpenAudioDevice(audio_name.empty() ? nullptr : audio_name.c_str(), 0, &desired, &obtained, 0);
    if (audio_dev != 0) {
        SDL_PauseAudioDevice(audio_dev, 0);
        bridge.audio_running.store(true);
    } else {
        std::cerr << "Unable to open the audio device: " << SDL_GetError() << '\n';
    }

    hammond::standalone::MidiDevice midi_in{};
    std::uint32_t next_midi_poll = 0;
    const auto connect_midi = [&]() {
        std::vector<std::string> ports;
        std::string err;
        if (!hammond::standalone::MidiDevice::enumerate_input_ports(ports, err)) return;
        std::string chosen = midi_port;
        if (chosen.empty()) {
            // First real port; ALSA's loopback "Midi Through" is not a keyboard.
            for (const auto& port : ports) {
                if (port.find("Midi Through") == std::string::npos) { chosen = port; break; }
            }
        }
        if (chosen.empty()) return;
        // A previous connection's inbox is reset with the audio callback held off.
        if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
        if (midi_in.is_quiescent()) bridge.midi.reset_quiescent();
        if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);
        if (midi_in.open(bridge.midi, chosen, err)) {
            std::cout << "MIDI input: " << chosen << '\n';
        } else {
            midi_in.close();
        }
    };
    connect_midi();
    bool learning = false;
    std::uint32_t learn_id = 0;

    EditorCallbacks cb{};
    cb.on_param_change = [&](std::uint32_t id, double norm) {
        if (learning) learn_id = id;
        (void)apply_production_parameter(controls, id, norm);
        bridge.set_controls(controls);
    };
    cb.on_preset_load = [&](std::size_t idx) {
        FactoryPreset fp{};
        if (factory_preset_by_index(idx, fp)) {
            controls = fp.controls;
            bridge.set_controls(controls);
        }
    };
    cb.on_note = [&](Manual manual, std::uint8_t midi_note, bool pressed) {
        bridge.queue_event({0, pressed ? EventType::NoteOn : EventType::NoteOff,
                            manual, midi_note, pressed ? 110.0 : 0.0});
    };
    cb.on_pedal = [&](std::uint8_t midi_note, bool pressed) {
        bridge.queue_event({0, pressed ? EventType::PedalOn : EventType::PedalOff, Manual::Lower,
                            static_cast<std::uint8_t>(midi_note - 35), pressed ? 110.0 : 0.0});
    };
    const auto save_preset = [&]() {
        std::string name;
        if (save_new_user_preset(data_dir, controls, name)) {
            editor.set_user_presets(list_user_presets(data_dir), name);
            std::cout << "Saved " << name << '\n';
        }
    };
    cb.on_user_save = save_preset;
    cb.on_user_load = [&](const std::string& name) {
        if (load_user_preset(data_dir, name, controls)) bridge.set_controls(controls);
    };
    editor.set_callbacks(std::move(cb));

    // The picture is drawn at the display's own resolution, up to the artwork's.
    SoftwareSurface surface{};
    SDL_Texture* tex = nullptr;
    float pixels_per_point = 1.0F;
    const auto fit_window = [&]() {
        SDL_GetWindowSize(window, &width, &height);
        int pixel_w = width;
        int pixel_h = height;
        (void)SDL_GetRendererOutputSize(renderer, &pixel_w, &pixel_h);
        const float shrink = std::min({1.0F, 2560.0F / static_cast<float>(pixel_w), 1600.0F / static_cast<float>(pixel_h)});
        surface.resize(std::max(1, static_cast<int>(static_cast<float>(pixel_w) * shrink)),
                       std::max(1, static_cast<int>(static_cast<float>(pixel_h) * shrink)));
        pixels_per_point = static_cast<float>(surface.width()) / static_cast<float>(std::max(1, width));
        if (tex) SDL_DestroyTexture(tex);
        tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING,
                                surface.width(), surface.height());
    };
    SDL_SetWindowMinimumSize(window, 800, 500);
    fit_window();
    const auto pointer = [&](auto action, int x, int y) {
        (editor.*action)(static_cast<float>(x) * pixels_per_point, static_cast<float>(y) * pixels_per_point,
                         surface.width(), surface.height());
    };
    std::uint64_t last_frame = SDL_GetPerformanceCounter();

    bool running = true;
    while (running) {
        SDL_Event ev{};
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                running = false;
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                fit_window();
            } else if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_LEAVE) {
                editor.mouse_leave();
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                pointer(&ConsoleEditor::mouse_down, ev.button.x, ev.button.y);
            } else if (ev.type == SDL_MOUSEMOTION) {
                pointer(&ConsoleEditor::mouse_move, ev.motion.x, ev.motion.y);
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                pointer(&ConsoleEditor::mouse_up, ev.button.x, ev.button.y);
            } else if (ev.type == SDL_MOUSEWHEEL) {
                editor.mouse_wheel(static_cast<float>(ev.wheel.y));
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                if (ev.key.keysym.sym == SDLK_F5) {
                    save_preset();
                } else if (ev.key.keysym.sym == SDLK_F9) {
                    // MIDI learn: move an on-screen control, then a hardware one.
                    learning = !learning;
                    learn_id = 0;
                    std::cout << (learning ? "MIDI learn: move an on-screen control, then a hardware control\n"
                                           : "MIDI learn cancelled\n");
                } else if (ev.key.keysym.sym == SDLK_SPACE) {
                    // Spacebar toggles Leslie Slow <-> Fast like a half-moon switch!
                    controls.extended.leslie_speed =
                        controls.extended.leslie_speed == LeslieSpeed::Fast ? LeslieSpeed::Slow : LeslieSpeed::Fast;
                    bridge.set_controls(controls);
                } else {
                    const int midi = keycode_to_midi(ev.key.keysym.sym);
                    if (midi >= 36 && midi <= 96) {
                        const Manual m = (controls.extended.midi_split_enabled &&
                                          midi < static_cast<int>(controls.extended.midi_split_note))
                                         ? Manual::Lower : Manual::Upper;
                        bridge.queue_event({0, EventType::NoteOn, m, static_cast<std::uint8_t>(midi), 115.0});
                    }
                }
            } else if (ev.type == SDL_KEYUP) {
                const int midi = keycode_to_midi(ev.key.keysym.sym);
                if (midi >= 36 && midi <= 96) {
                    bridge.queue_event({0, EventType::NoteOff, Manual::Upper, static_cast<std::uint8_t>(midi), 0.0});
                    bridge.queue_event({0, EventType::NoteOff, Manual::Lower, static_cast<std::uint8_t>(midi), 0.0});
                }
            }
        }

        for (auto read = bridge.controller_read.load(std::memory_order_relaxed);
             read != bridge.controller_write.load(std::memory_order_acquire);
             bridge.controller_read.store(++read, std::memory_order_release)) {
            const auto message = bridge.controllers[read % bridge.controllers.size()];
            if ((message[0] & 0xF0U) == 0xC0U) { // Program change: factory preset.
                FactoryPreset fp{};
                if (factory_preset_by_index(message[1], fp)) {
                    controls = fp.controls;
                    bridge.set_controls(controls);
                    editor.set_active_preset(message[1]);
                    editor.set_user_presets(list_user_presets(data_dir));
                }
                continue;
            }
            const auto division = midi_division(static_cast<std::uint8_t>(message[0] & 0x0FU));
            if (learning && learn_id != 0 && message[1] < 120) {
                controller_map.learn(division, message[1], learn_id);
                (void)write_text_file(map_file, controller_map.serialize());
                learning = false;
                std::cout << "MIDI learn: CC" << static_cast<int>(message[1]) << " assigned\n";
            }
            const auto id = controller_map.lookup(division, message[1]);
            if (id != 0 && apply_production_parameter(controls, id, message[2] / 127.0)) {
                bridge.set_controls(controls);
            }
        }

        // Watch for unplugged or newly plugged keyboards.
        if (SDL_GetTicks() >= next_midi_poll) {
            next_midi_poll = SDL_GetTicks() + 1000;
            std::string err;
            if (!midi_in.is_open()) {
                connect_midi();
            } else if (!midi_in.poll_connection(err) || bridge.midi.faults() != 0) {
                std::cerr << "MIDI input lost: " << err << '\n';
                midi_in.close();
                if (audio_dev != 0) SDL_LockAudioDevice(audio_dev);
                bridge.keys.reset();
                if (audio_dev != 0) SDL_UnlockAudioDevice(audio_dev);
                bridge.queue_event({0, EventType::AllNotesOff, Manual::Upper, 0, 0.0});
                bridge.queue_event({0, EventType::AllNotesOff, Manual::Lower, 0, 0.0});
                bridge.queue_event({0, EventType::PedalAllNotesOff, Manual::Lower, 0, 0.0});
            }
        }

        const std::uint64_t now = SDL_GetPerformanceCounter();
        const double seconds = static_cast<double>(now - last_frame) / static_cast<double>(SDL_GetPerformanceFrequency());
        last_frame = now;
        const LiveTelemetry live = bridge.read_live();
        editor.set_state(controls, live.rotor);
        editor.set_live(live);
        const Rect moved = editor.animate(surface, seconds);
        if (tex && moved.w > 0.0F && moved.h > 0.0F) {
            const SDL_Rect area{static_cast<int>(moved.x), static_cast<int>(moved.y),
                                static_cast<int>(moved.w), static_cast<int>(moved.h)};
            SDL_UpdateTexture(tex, &area, surface.rgba_data() + (area.y * surface.width() + area.x) * 4,
                              surface.width() * 4);
        }
        if (tex) SDL_RenderCopy(renderer, tex, nullptr, nullptr);
        SDL_RenderPresent(renderer); // Waits for the display where it can.
        const auto spent = (SDL_GetPerformanceCounter() - now) * 1000U / SDL_GetPerformanceFrequency();
        if (spent < 15U) SDL_Delay(static_cast<Uint32>(15U - spent));
    }

    if (audio_dev != 0) SDL_CloseAudioDevice(audio_dev);
    midi_in.close();
    if (!session_file.empty()) (void)write_controls_file(session_file, controls);
    if (tex) SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return EXIT_SUCCESS;
}
