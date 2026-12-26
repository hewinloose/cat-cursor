import Foundation
import CoreAudio
import AudioToolbox

/// Listens to macOS default output device volume and mute changes via public CoreAudio APIs.
/// Automatically rebinds listeners when the user switches audio outputs (speakers, AirPods, HDMI, etc.).
@MainActor
public final class VolumeMonitor {
    public var onVolumeChange: ((Float, Bool) -> Void)?

    private var currentDeviceID: AudioDeviceID = kAudioObjectUnknown
    private var defaultDeviceBlock: AudioObjectPropertyListenerBlock?
    private var volumeListenerBlock: AudioObjectPropertyListenerBlock?
    private var muteListenerBlock: AudioObjectPropertyListenerBlock?
    private var boundVolumeAddresses: [AudioObjectPropertyAddress] = []

    private var lastVolume: Float = -1
    private var lastMuted: Bool?
    private var isRunning = false

    public init() {}

    public func start() {
        guard !isRunning else { return }
        isRunning = true

        var defaultAddr = AudioObjectPropertyAddress(
            mSelector: kAudioHardwarePropertyDefaultOutputDevice,
            mScope: kAudioObjectPropertyScopeGlobal,
            mElement: kAudioObjectPropertyElementMain
        )

        let block: AudioObjectPropertyListenerBlock = { [weak self] _, _ in
            Task { @MainActor [weak self] in
                self?.rebindDefaultDevice(emitInitial: false)
            }
        }
        defaultDeviceBlock = block

        AudioObjectAddPropertyListenerBlock(
            AudioObjectID(kAudioObjectSystemObject),
            &defaultAddr,
            DispatchQueue.main,
            block
        )

        rebindDefaultDevice(emitInitial: false)
    }

    public func stop() {
        guard isRunning else { return }
        isRunning = false
        unbindDeviceListeners()

        if let block = defaultDeviceBlock {
            var defaultAddr = AudioObjectPropertyAddress(
                mSelector: kAudioHardwarePropertyDefaultOutputDevice,
                mScope: kAudioObjectPropertyScopeGlobal,
                mElement: kAudioObjectPropertyElementMain
            )
            AudioObjectRemovePropertyListenerBlock(
                AudioObjectID(kAudioObjectSystemObject),
                &defaultAddr,
                DispatchQueue.main,
                block
            )
            defaultDeviceBlock = nil
        }
    }

    /// Reads the current macOS output volume (`0.0 ... 1.0`) and mute state.
    public func currentOutputState() -> (volume: Float, muted: Bool) {
        let device = currentDeviceID != kAudioObjectUnknown ? currentDeviceID : queryDefaultOutputDevice()
        guard device != kAudioObjectUnknown else { return (0.5, false) }
        return (readVolume(device: device), readMute(device: device))
    }

    // MARK: - Device Binding

    private func rebindDefaultDevice(emitInitial: Bool) {
        unbindDeviceListeners()
        let device = queryDefaultOutputDevice()
        currentDeviceID = device
        guard device != kAudioObjectUnknown else { return }

        // Seed baseline without firing a false meow on startup
        let initialVol = readVolume(device: device)
        let initialMute = readMute(device: device)
        lastVolume = initialVol
        lastMuted = initialMute

        let volBlock: AudioObjectPropertyListenerBlock = { [weak self] _, _ in
            Task { @MainActor [weak self] in
                self?.handlePropertyChanged()
            }
        }
        volumeListenerBlock = volBlock

        let candidateAddresses: [AudioObjectPropertyAddress] = [
            AudioObjectPropertyAddress(
                mSelector: kAudioHardwareServiceDeviceProperty_VirtualMainVolume,
                mScope: kAudioDevicePropertyScopeOutput,
                mElement: kAudioObjectPropertyElementMain
            ),
            AudioObjectPropertyAddress(
                mSelector: kAudioDevicePropertyVolumeScalar,
                mScope: kAudioDevicePropertyScopeOutput,
                mElement: kAudioObjectPropertyElementMain
            ),
            AudioObjectPropertyAddress(
                mSelector: kAudioDevicePropertyVolumeScalar,
                mScope: kAudioDevicePropertyScopeOutput,
                mElement: 1
            )
        ]

        for var addr in candidateAddresses {
            if AudioObjectHasProperty(device, &addr) {
                let status = AudioObjectAddPropertyListenerBlock(device, &addr, DispatchQueue.main, volBlock)
                if status == noErr {
                    boundVolumeAddresses.append(addr)
                }
            }
        }

        var muteAddr = AudioObjectPropertyAddress(
            mSelector: kAudioDevicePropertyMute,
            mScope: kAudioDevicePropertyScopeOutput,
            mElement: kAudioObjectPropertyElementMain
        )
        if AudioObjectHasProperty(device, &muteAddr) {
            let mBlock: AudioObjectPropertyListenerBlock = { [weak self] _, _ in
                Task { @MainActor [weak self] in
                    self?.handlePropertyChanged()
                }
            }
            if AudioObjectAddPropertyListenerBlock(device, &muteAddr, DispatchQueue.main, mBlock) == noErr {
                muteListenerBlock = mBlock
            }
        }

        if emitInitial {
            onVolumeChange?(initialVol, initialMute)
        }
    }

    private func unbindDeviceListeners() {
        let device = currentDeviceID
        if device != kAudioObjectUnknown {
            if let vBlock = volumeListenerBlock {
                for var addr in boundVolumeAddresses {
                    AudioObjectRemovePropertyListenerBlock(device, &addr, DispatchQueue.main, vBlock)
                }
            }
            if let mBlock = muteListenerBlock {
                var muteAddr = AudioObjectPropertyAddress(
                    mSelector: kAudioDevicePropertyMute,
                    mScope: kAudioDevicePropertyScopeOutput,
                    mElement: kAudioObjectPropertyElementMain
                )
                AudioObjectRemovePropertyListenerBlock(device, &muteAddr, DispatchQueue.main, mBlock)
            }
        }
        boundVolumeAddresses.removeAll()
        volumeListenerBlock = nil
        muteListenerBlock = nil
        currentDeviceID = kAudioObjectUnknown
    }

    private func handlePropertyChanged() {
        guard currentDeviceID != kAudioObjectUnknown else { return }
        let vol = readVolume(device: currentDeviceID)
        let muted = readMute(device: currentDeviceID)

        let volChanged = abs(vol - lastVolume) > 0.004
        let muteChanged = (lastMuted != muted)
        guard volChanged || muteChanged else { return }

        lastVolume = vol
        lastMuted = muted
        onVolumeChange?(vol, muted)
    }

    // MARK: - CoreAudio Queries

    private func queryDefaultOutputDevice() -> AudioDeviceID {
        var deviceID = AudioDeviceID(kAudioObjectUnknown)
        var size = UInt32(MemoryLayout<AudioDeviceID>.size)
        var addr = AudioObjectPropertyAddress(
            mSelector: kAudioHardwarePropertyDefaultOutputDevice,
            mScope: kAudioObjectPropertyScopeGlobal,
            mElement: kAudioObjectPropertyElementMain
        )
        let status = AudioObjectGetPropertyData(
            AudioObjectID(kAudioObjectSystemObject),
            &addr,
            0,
            nil,
            &size,
            &deviceID
        )
        return status == noErr ? deviceID : kAudioObjectUnknown
    }

    private func readVolume(device: AudioDeviceID) -> Float {
        let selectors: [(AudioObjectPropertySelector, AudioObjectPropertyElement)] = [
            (kAudioHardwareServiceDeviceProperty_VirtualMainVolume, kAudioObjectPropertyElementMain),
            (kAudioDevicePropertyVolumeScalar, kAudioObjectPropertyElementMain),
            (kAudioDevicePropertyVolumeScalar, 1),
            (kAudioDevicePropertyVolumeScalar, 2)
        ]

        for (selector, element) in selectors {
            var addr = AudioObjectPropertyAddress(
                mSelector: selector,
                mScope: kAudioDevicePropertyScopeOutput,
                mElement: element
            )
            guard AudioObjectHasProperty(device, &addr) else { continue }
            var vol: Float32 = 0
            var size = UInt32(MemoryLayout<Float32>.size)
            if AudioObjectGetPropertyData(device, &addr, 0, nil, &size, &vol) == noErr {
                return min(max(vol, 0), 1)
            }
        }
        return lastVolume >= 0 ? lastVolume : 0.5
    }

    private func readMute(device: AudioDeviceID) -> Bool {
        var addr = AudioObjectPropertyAddress(
            mSelector: kAudioDevicePropertyMute,
            mScope: kAudioDevicePropertyScopeOutput,
            mElement: kAudioObjectPropertyElementMain
        )
        guard AudioObjectHasProperty(device, &addr) else { return false }
        var muted: UInt32 = 0
        var size = UInt32(MemoryLayout<UInt32>.size)
        if AudioObjectGetPropertyData(device, &addr, 0, nil, &size, &muted) == noErr {
            return muted != 0
        }
        return false
    }
}
