// SPDX-License-Identifier: GPL-2.0-or-later
// OpenRGB API 5 integration follows FallenG101's GPL F75 Wireless plugin.
#include "OpenRGBPluginInterface.h"
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <atomic>
#include <condition_variable>
#include <QFile>
#include <QLabel>
#include <climits>
#include <chrono>
#include <mutex>
#include <optional>
#include <thread>
#include "hid_transport.h"

class F75MaxPlugin : public QObject, public OpenRGBPluginInterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID OpenRGBPluginInterface_IID FILE "metadata.json")
    Q_INTERFACES(OpenRGBPluginInterface)

    using Clock = std::chrono::steady_clock;
    enum class Status { Waiting, Wired, Wireless, Applying, Applied, Failed, Mock, NoHid };

    OpenRGBPluginAPIInterface* api = nullptr;
    RGBControllerInterface* controller = nullptr;
    std::mutex mutex;
    std::condition_variable changed;
    max75::Frame latest{};
    bool active = false;
    std::optional<max75::Frame> wirelessSnapshot;
    unsigned long long generation = 0;
    std::atomic<bool> running{false};
    std::atomic<Status> status{Status::Waiting};
    std::atomic<unsigned> wiredFpsTenths{0};
    std::atomic<bool> compactWired{false};
    std::thread worker;
    QPointer<QWidget> widget;
    QPointer<QLabel> label;
    QPointer<QPushButton> applyButton;

    static void update(void* pointer) {
        auto& self = *static_cast<F75MaxPlugin*>(pointer);
        std::lock_guard<std::mutex> lock(self.mutex);
        if (!self.running || !self.controller) return;
        max75::Frame frame{};
        for (unsigned i = 0; i < max75::keys.size(); ++i) frame[i] = self.controller->GetColor(i) & 0xffffff;
        if (self.active && frame == self.latest) return;
        self.latest = frame;
        self.active = true;
        ++self.generation;
        self.changed.notify_one();
    }

    static void updatePartial(void* pointer, int) { update(pointer); }

    static void saveWireless(void* pointer) {
        auto& self = *static_cast<F75MaxPlugin*>(pointer);
        std::lock_guard<std::mutex> lock(self.mutex);
        if (!self.running || !self.controller) return;
        max75::Frame snapshot{};
        for (unsigned i = 0; i < max75::keys.size(); ++i) {
            snapshot[i] = self.controller->GetColor(i) & 0xffffff;
        }
        self.wirelessSnapshot = snapshot;
        self.changed.notify_one();
    }

    void wait(unsigned milliseconds) {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] { return !running; });
    }

    void waitForFrame(unsigned long long lastGeneration, unsigned milliseconds) {
        std::unique_lock<std::mutex> lock(mutex);
        changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, lastGeneration] {
            return !running || generation != lastGeneration;
        });
    }

    void writeMock(const max75::Frame& colors) {
        const auto output = qEnvironmentVariable("F75MAX_MOCK_OUTPUT");
        if (output.isEmpty()) return;
        QFile file(output);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        const auto pages = max75::livePages(colors);
        for (std::size_t i = 0; i < max75::compactLivePages; ++i) {
            const auto& packet = pages[i];
            file.write(reinterpret_cast<const char*>(packet.data()), packet.size());
        }
    }

    void run() {
        using namespace std::chrono_literals;
        const bool mock = qEnvironmentVariableIsSet("F75MAX_MOCK");
        max75::HidTransport hid;
        if (!mock && !hid.available()) { status = Status::NoHid; return; }
        unsigned long long lastGeneration = 0;
        auto lastFrame = Clock::time_point{};
        auto checkCable = Clock::time_point{};
        bool haveSent = false;
        auto rateStart = Clock::now();
        unsigned rateFrames = 0;
        while (running) {
            if (!mock && (hid.link() == max75::Link::Wireless ||
                          (hid.link() == max75::Link::Wired && !haveSent)) && Clock::now() >= checkCable) {
                checkCable = Clock::now() + 1s;
                const bool cable = hid.wiredPresent();
                if ((hid.link() == max75::Link::Wireless && cable) ||
                    (hid.link() == max75::Link::Wired && !cable)) hid.reset();
            }
            if (!mock && hid.link() == max75::Link::None) {
                status = Status::Waiting;
                wiredFpsTenths = 0;
                if (!hid.connect()) { wait(700); continue; }
                haveSent = false;
                rateFrames = 0;
                rateStart = Clock::now();
                status = hid.link() == max75::Link::Wired ? Status::Wired : Status::Wireless;
            }

            max75::Frame frame;
            bool ready;
            std::optional<max75::Frame> request;
            unsigned long long id;
            {
                std::lock_guard<std::mutex> lock(mutex);
                ready = active;
                frame = latest;
                id = generation;
                request = wirelessSnapshot;
                wirelessSnapshot.reset();
            }

            if (mock || hid.link() == max75::Link::Wired) {
                status = mock ? Status::Mock : Status::Wired;
                compactWired = mock || hid.usingCompactFrames();
                if (ready && (!haveSent || id != lastGeneration || Clock::now() - lastFrame >= 400ms)) {
                    if (mock) writeMock(frame);
                    else if (!hid.sendLive(frame)) {
                        status = Status::Failed;
                        wiredFpsTenths = 0;
                        const bool recovering = hid.needsProtocolRecovery();
                        hid.reset();
                        wait(recovering ? 100 : 700);
                        continue;
                    }
                    haveSent = true;
                    lastGeneration = id;
                    lastFrame = Clock::now();
                    ++rateFrames;
                }
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - rateStart).count();
                if (elapsed >= 1000) {
                    wiredFpsTenths = static_cast<unsigned>(rateFrames * 10000ULL / elapsed);
                    rateFrames = 0;
                    rateStart = Clock::now();
                }
                // Immediately send the latest queued frame when Effects has
                // produced one; otherwise sleep until a change or keepalive.
                waitForFrame(lastGeneration, ready ? 400 : 100);
            } else {
                // Configuration table writes are performed only by the user's
                // Apply button because the receiver may persist them in flash.
                if (request) {
                    status = Status::Applying;
                    if (hid.sendWirelessStatic(*request)) status = Status::Applied;
                    else { status = Status::Failed; hid.reset(); wait(700); }
                }
                wait(100);
            }
        }
    }

    RGBController_Setup setup() {
        RGBController_Setup s{};
        s.name = "AULA F75 Max";
        s.vendor = "AULA";
        s.description = "F75 Max ANSI keyboard RGB";
        s.location = "USB 0C45:800A / 2.4G 05AC:024F";
        s.type = DEVICE_TYPE_KEYBOARD;
        s.flags = 0;
        s.active_mode = 0;
        mode direct;
        direct.name = "Direct";
        direct.flags = MODE_FLAG_HAS_PER_LED_COLOR;
        direct.color_mode = MODE_COLORS_PER_LED;
        s.modes.push_back(direct);
        mode wireless;
        wireless.name = "Wireless Static";
        wireless.flags = MODE_FLAG_HAS_PER_LED_COLOR | MODE_FLAG_MANUAL_SAVE;
        wireless.color_mode = MODE_COLORS_PER_LED;
        s.modes.push_back(wireless);
        zone z;
        z.name = "Keyboard";
        z.type = ZONE_TYPE_MATRIX;
        z.leds_count = z.leds_min = z.leds_max = static_cast<unsigned>(max75::keys.size());
        std::array<unsigned, 6 * 15> grid;
        grid.fill(UINT_MAX);
        for (unsigned i = 0; i < max75::keys.size(); ++i) {
            const auto& key = max75::keys[i];
            led item;
            item.name = key.name;
            item.value = key.index;
            s.leds.push_back(item);
            grid[key.row * 15 + key.column] = i;
        }
        z.matrix_map.Set(6, 15, grid.data());
        s.zones.push_back(z);
        s.object_ptr = this;
        s.DeviceUpdateLEDs = update;
        s.DeviceUpdateZoneLEDs = updatePartial;
        s.DeviceUpdateSingleLED = updatePartial;
        s.DeviceUpdateMode = update;
        s.DeviceSaveMode = saveWireless;
        return s;
    }

public:
    ~F75MaxPlugin() override { Unload(); }

    OpenRGBPluginInfo GetPluginInfo() override {
        OpenRGBPluginInfo info{};
        info.Name = "AULA F75 Max";
        info.Description = "F75 Max per-key lighting";
        info.Version = "0.1.7";
        info.Location = OPENRGB_PLUGIN_LOCATION_SETTINGS;
        info.Label = "AULA F75 Max";
        return info;
    }

    unsigned GetPluginAPIVersion() override { return OPENRGB_PLUGIN_API_VERSION; }

    void Load(OpenRGBPluginAPIInterface* host) override {
        if (running) return;
        api = host;
        auto settings = setup();
        controller = api->CreateVirtualRGBController(&settings);
        if (!controller) return;
        active = false;
        generation = 0;
        running = true;
        worker = std::thread(&F75MaxPlugin::run, this);
        api->RegisterVirtualRGBController(controller);

        // Isolated smoke test. No HID data leaves this process in mock mode.
        if (qEnvironmentVariableIsSet("F75MAX_MOCK")) {
            QTimer::singleShot(700, this, [this] {
                if (!running || controller->GetLEDCount() != max75::keys.size() ||
                    controller->GetModeCount() != 2 || controller->GetModeName(1) != "Wireless Static" ||
                    !(controller->GetModeFlags(1) & MODE_FLAG_MANUAL_SAVE)) return;
                controller->SetAllColors(0);
                controller->SetColor(0, 0x0000ff);
                controller->SetColor(79, 0x00ff00);
                controller->UpdateLEDs();
            });
        }
    }

    void Unload() override {
        if (!running.exchange(false)) return;
        changed.notify_all();
        if (worker.joinable()) worker.join();
        api->UnregisterVirtualRGBController(controller);
        {
            std::lock_guard<std::mutex> lock(mutex);
            active = false;
            wirelessSnapshot.reset();
        }
        api->DeleteVirtualRGBController(controller);
        controller = nullptr;
        status = Status::Waiting;
        wiredFpsTenths = 0;
    }

    QWidget* GetWidget() override {
        if (widget) return widget;
        widget = new QWidget;
        auto* layout = new QVBoxLayout(widget);
        label = new QLabel("Waiting for F75 Max", widget);
        label->setWordWrap(true);
        layout->addWidget(label);
        applyButton = new QPushButton("Apply current keyboard colors over 2.4 GHz", widget);
        applyButton->setEnabled(false);
        layout->addWidget(applyButton);
        layout->addStretch();
        connect(applyButton, &QPushButton::clicked, this, [this] { saveWireless(this); });
        auto* timer = new QTimer(widget);
        connect(timer, &QTimer::timeout, this, [this] {
            const auto state = status.load();
            switch (state) {
                case Status::Waiting: label->setText("Waiting for F75 Max. Connect USB or wake the 2.4 GHz receiver."); break;
                case Status::Wired: {
                    const auto rate = wiredFpsTenths.load();
                    label->setText(QString("USB connected. Direct per-key RGB and OpenRGB Effects are enabled.\n%1 frame format — %2 FPS transmitted (depends on the effect).")
                        .arg(compactWired.load() ? "Six-page adaptive" : "Eight-page compatibility")
                        .arg(rate / 10.0, 0, 'f', 1));
                    break;
                }
                case Status::Wireless: label->setText("2.4 GHz connected. In Devices, select Wireless Static, choose colors, and click Save To Device. The Apply button below also saves the current colors."); break;
                case Status::Applying: label->setText("Sending wireless per-key settings..."); break;
                case Status::Applied: label->setText("Wireless per-key settings acknowledged by the keyboard."); break;
                case Status::Failed: label->setText("HID transfer failed. Waiting to reconnect."); break;
                case Status::Mock: label->setText("Simulation mode."); break;
                case Status::NoHid: label->setText("Native HIDAPI transport is unavailable."); break;
            }
            applyButton->setEnabled(state == Status::Wireless || state == Status::Applied);
        });
        timer->start(250);
        return widget;
    }

    QMenu* GetTrayMenu() override { return nullptr; }
    void OnProfileAboutToLoad() override {}
    void OnProfileLoad(nlohmann::json) override {}
    nlohmann::json OnProfileSave() override { return nlohmann::json::object(); }
    unsigned char* OnSDKCommand(unsigned, unsigned char*, unsigned* size) override {
        if (size) *size = 0;
        return nullptr;
    }
    void ProfileManagerUpdated(unsigned) override {}
    void ResourceManagerUpdated(unsigned) override {}
    void SettingsManagerUpdated(unsigned) override {}
};

#include "F75Max.moc"
