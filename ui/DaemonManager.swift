// SPDX-License-Identifier: GPL-3.0-only
//
// Copyright (C) 2026 RHPT.
//
// This file is part of JankyBorders Studio, a front-end and fork of
// JankyBorders, and is licensed under the GNU General Public License v3.0.
// This program comes with ABSOLUTELY NO WARRANTY; see LICENSE for details.

import AppKit
import ApplicationServices
import CoreGraphics
import Darwin
import Foundation
import ServiceManagement
import SwiftUI

// MARK: - Daemon & LaunchAgent State

enum DaemonRunState: Equatable {
    case stopped
    case unverified
    case runningBundled(pid: Int32, path: String)
    case runningExternal(pid: Int32, path: String, isHomebrewService: Bool)

    var pid: Int32? {
        switch self {
        case let .runningBundled(pid, _), let .runningExternal(pid, _, _): return pid
        case .stopped, .unverified: return nil
        }
    }

    var isRunning: Bool {
        switch self {
        case .stopped, .unverified: return false
        case .runningBundled, .runningExternal: return true
        }
    }

    var isBundled: Bool {
        if case .runningBundled = self { return true }
        return false
    }

    var statusLabel: String {
        switch self {
        case .unverified: return "Engine identity unverified"
        case .stopped:
            return "Daemon Stopped"
        case .runningBundled(let pid, _):
            return "Running (PID \(String(pid)))"
        case .runningExternal(let pid, _, let isBrew):
            let pidString = String(pid)
            return isBrew ? "External Homebrew Daemon (PID \(pidString))" : "External Daemon (PID \(pidString))"
        }
    }
}

struct ToastMessage: Identifiable, Equatable {
    let id = UUID()
    let icon: String
    let text: String
    let isError: Bool
}

// MARK: - App Store / ViewModel

@MainActor
final class BordersAppStore: ObservableObject {
    static let appBundleIdentifier = "com.rhpt.JankyBordersStudio"
    nonisolated static let legacyDaemonAgentLabel = "com.rhpt.JankyBordersStudio.daemon"
    static let legacyDaemonAgentPlistName = legacyDaemonAgentLabel + ".plist"
    nonisolated static let daemonAgentLabel = "com.rhpt.JankyBordersStudio.daemon.v2"
    static let daemonAgentPlistName = daemonAgentLabel + ".plist"
    static let homebrewAgentLabel = "homebrew.mxcl.borders"

    @Published var config: BordersConfiguration {
        didSet {
            guard !isSuppressingLiveApply else { return }
            persistDraftConfig()
            if liveApplyEnabled {
                scheduleLiveApply()
            }
        }
    }

    @Published var liveApplyEnabled: Bool = true {
        didSet {
            UserDefaults.standard.set(liveApplyEnabled, forKey: "jb.liveApplyEnabled")
        }
    }

    @Published var autoSaveBordersrc: Bool = true {
        didSet {
            UserDefaults.standard.set(autoSaveBordersrc, forKey: "jb.autoSaveBordersrc")
        }
    }

    @Published private(set) var daemonState: DaemonRunState = .stopped
    @Published private(set) var daemonLoginEnabled: Bool = false
    @Published private(set) var daemonLoginRequiresApproval: Bool = false
    @Published private(set) var axTrusted: Bool?
    @Published private(set) var engineUsesAX = false
    private var observedStart: Date?
    private var engineJob: String?
    private var changingService = false
    private var lastMigrationAttempt: BundledAgentStatus?
    private var replayedProcess: Date?
    private let updateQueue = DispatchQueue(label: "com.rhpt.JankyBordersStudio.updates")

    @Published var customPresets: [BorderPreset] = []
    @Published var windowOverrides: [WindowOverrideConfig] = []
    @Published var openWindows: [OpenWindowInfo] = []

    @Published var configFileNotice: String?
    @Published var toast: ToastMessage?
    @Published var previewFocusedIndex: Int = 0
    @Published var previewFocusProgress: Double = 1.0

    private var isSuppressingLiveApply = false
    private var liveApplyWorkItem: DispatchWorkItem?
    private var statusTimer: Timer?
    private var fadeAnimationTimer: Timer?
    private var managedProcess: Process?

    private let draftDefaultsKey = "jb.savedConfigurationJSON"
    private let presetsDefaultsKey = "jb.customPresetsJSON"
    private let overridesDefaultsKey = "jb.windowOverridesJSON"

    init() {
        let savedLive = UserDefaults.standard.object(forKey: "jb.liveApplyEnabled") as? Bool ?? true
        let savedAutoSave = UserDefaults.standard.object(forKey: "jb.autoSaveBordersrc") as? Bool ?? true
        self.liveApplyEnabled = savedLive
        self.autoSaveBordersrc = savedAutoSave

        // Load saved draft config, or import existing ~/.config/borders/bordersrc on first launch
        if let data = UserDefaults.standard.data(forKey: draftDefaultsKey),
           let decoded = try? JSONDecoder().decode(BordersConfiguration.self, from: data) {
            self.config = decoded
        } else if let rcContent = Self.readExistingBordersrc(),
                  let imported = BordersConfiguration.parseBordersrc(rcContent) {
            self.config = imported
        } else {
            self.config = BordersConfiguration()
        }

        if let presetData = UserDefaults.standard.data(forKey: presetsDefaultsKey),
           let decoded = try? JSONDecoder().decode([BorderPreset].self, from: presetData) {
            self.customPresets = decoded
        }

        if let overrideData = UserDefaults.standard.data(forKey: overridesDefaultsKey),
           let decoded = try? JSONDecoder().decode([WindowOverrideConfig].self, from: overrideData) {
            self.windowOverrides = decoded
        }

        guard ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil else { return }
        refreshSystemStatus()
        migrateLegacyLaunchAgentsIfNeeded()
        refreshOpenWindows()

        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { [weak self] in
            self?.restartOutdatedBundledDaemonIfNeeded()
        }

        statusTimer = Timer.scheduledTimer(withTimeInterval: 2.5, repeats: true) { [weak self] _ in
            Task { @MainActor in
                self?.refreshSystemStatus()
                self?.migrateBundledAgentIfNeeded()
            }
        }
    }

    // MARK: - Paths

    var bundledBordersPath: String {
        if let execURL = Bundle.main.executableURL {
            let sibling = execURL.deletingLastPathComponent().appendingPathComponent("borders")
            if FileManager.default.isExecutableFile(atPath: sibling.path) {
                return sibling.path
            }
        }
        return Bundle.main.bundleURL.appendingPathComponent("Contents/MacOS/borders").path
    }

    var bordersrcURL: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent(".config/borders/bordersrc")
    }

    var launchAgentsDir: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/LaunchAgents")
    }

    var daemonPlistURL: URL {
        launchAgentsDir.appendingPathComponent("\(Self.legacyDaemonAgentLabel).plist")
    }

    var homebrewPlistURL: URL {
        launchAgentsDir.appendingPathComponent("\(Self.homebrewAgentLabel).plist")
    }

    private var daemonService: SMAppService {
        SMAppService.agent(plistName: Self.daemonAgentPlistName)
    }

    private var legacyDaemonService: SMAppService {
        SMAppService.agent(plistName: Self.legacyDaemonAgentPlistName)
    }

    private var bundledAgentStatus: BundledAgentStatus {
        BundledAgentStatus(current: daemonService.status, legacy: legacyDaemonService.status)
    }

    var hasBundledDaemonPlist: Bool {
        let path = Bundle.main.bundleURL
            .appendingPathComponent("Contents/Library/LaunchAgents/\(Self.daemonAgentPlistName)").path
        return FileManager.default.fileExists(atPath: path)
    }

    // MARK: - Status Inspection

    func refreshSystemStatus() {
        let status = bundledAgentStatus
        daemonLoginRequiresApproval = status.requiresApproval
        daemonLoginEnabled = status.enabledLabel != nil
        if !hasBundledDaemonPlist && FileManager.default.fileExists(atPath: daemonPlistURL.path) {
            daemonLoginEnabled = (try? jobInfo(Self.legacyDaemonAgentLabel)) != nil
        }
        daemonState = inspectRunningDaemon()
        reconcileWindowOverrides()
        if daemonState.isRunning {
            if replayedProcess != observedStart {
                replayedProcess = observedStart
                reapplyAllWindowOverrides()
            }
        } else {
            replayedProcess = nil
        }
        if status.current == .enabled && FileManager.default.fileExists(atPath: migration.recovery.path)
            && !FileManager.default.fileExists(atPath: daemonPlistURL.path)
            && ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil
            && Bundle.main.bundlePath.hasPrefix("/Applications/") {
            do { try FileManager.default.removeItem(at: migration.recovery) }
            catch { report(error) }
        }
    }

    private var migration: LoginAgentMigration {
        let recovery = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Application Support/JankyBorders Studio/legacy-agent-recovery.plist")
        return LoginAgentMigration(legacy: daemonPlistURL, recovery: recovery)
    }

    private func report(_ error: Error) {
        showToast(icon: "exclamationmark.triangle.fill", text: error.localizedDescription, isError: true)
    }

    private func launchctlAsync(_ arguments: [String]) async throws {
        try await CommandOutput.runAsync("/bin/launchctl", arguments).checked("launchctl " + arguments[0])
    }

    private var domain: String { "gui/\(getuid())" }

    private func jobInfo(_ label: String) throws -> String? {
        let result = try CommandOutput.run("/bin/launchctl", ["print", "\(domain)/\(label)"])
        if result.status != 0 && result.text.contains("Could not find service") { return nil }
        return try result.checked("Inspect login item")
    }

    private func jobInfoAsync(_ label: String) async throws -> String? {
        let result = try await CommandOutput.runAsync("/bin/launchctl", ["print", "\(domain)/\(label)"])
        if result.status != 0 && result.text.contains("Could not find service") { return nil }
        return try result.checked("Inspect login item")
    }

    private static func jobPID(in output: String) -> Int32? {
        for line in output.split(separator: "\n") {
            let value = line.trimmingCharacters(in: .whitespaces)
            if value.hasPrefix("pid = ") { return Int32(value.dropFirst(6)) }
        }
        return nil
    }

    private func jobPID(_ label: String) -> Int32? {
        guard let output = try? jobInfo(label) else { return nil }
        return Self.jobPID(in: output)
    }

    private func jobPIDAsync(_ label: String) async -> Int32? {
        guard let output = try? await jobInfoAsync(label) else { return nil }
        return Self.jobPID(in: output)
    }

    private func enableBundledAgent() async throws {
        try saveBordersrcSilently(config)
        await registerAppBundleWithLaunchServices()
        try await migration.enable(
            status: { daemonService.status },
            loaded: { try await self.jobInfoAsync(Self.legacyDaemonAgentLabel) != nil },
            unload: { try await self.launchctlAsync(["bootout", "\(self.domain)/\(Self.legacyDaemonAgentLabel)"]) },
            load: { try await self.launchctlAsync(["bootstrap", self.domain, self.daemonPlistURL.path]) },
            register: { try daemonService.register() }
        )
    }

    private func migrateBundledAgentIfNeeded() {
        guard !changingService, hasBundledDaemonPlist,
              ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil
        else { return }
        if !Bundle.main.bundlePath.hasPrefix("/Applications/"),
           FileManager.default.fileExists(atPath: "/Applications/JankyBorders Studio.app") {
            return
        }
        // The status timer polls every 2.5 seconds. Retry on a status
        // transition or next launch, not on every tick after a failure.
        let status = bundledAgentStatus
        guard status != lastMigrationAttempt else { return }
        lastMigrationAttempt = status
        guard status.shouldMigrate else { return }
        changeService {
            await self.registerAppBundleWithLaunchServices()
            let migrated = try await BundledAgentMigration.migrate(
                oldStatus: { self.legacyDaemonService.status },
                newStatus: { self.daemonService.status },
                register: { try self.daemonService.register() },
                unregisterOld: { try await self.legacyDaemonService.unregister() }
            )
            self.refreshSystemStatus()
            if migrated, self.daemonState == .stopped {
                // RunAtLoad may already have started the new job. Never
                // terminate a live engine merely to finish registration.
                try await self.startEngine()
            } else if self.daemonLoginRequiresApproval {
                self.showToast(icon: "exclamationmark.shield.fill", text: "Approve the replacement login item in Login Items")
            }
            self.refreshSystemStatus()
        }
    }

    /// Migrates legacy ~/Library/LaunchAgents plists (which macOS groups under the developer
    /// certificate name) to bundled Contents/Library/LaunchAgents SMAppService items grouped under
    /// the JankyBorders app bundle. Skipped during XCTest or temporary DerivedData runs when
    /// /Applications/JankyBorders Studio.app is already installed.
    private func migrateLegacyLaunchAgentsIfNeeded() {
        guard ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil else { return }
        let fm = FileManager.default
        if !Bundle.main.bundlePath.hasPrefix("/Applications/"),
           fm.fileExists(atPath: "/Applications/JankyBorders Studio.app") {
            return
        }

        let uid = getuid()

        if hasBundledDaemonPlist && (fm.fileExists(atPath: daemonPlistURL.path)
                                     || fm.fileExists(atPath: migration.recovery.path)) {
            changeService {
                try await self.enableBundledAgent()
                self.refreshSystemStatus()
            }
        } else if !hasBundledDaemonPlist,
                  fm.fileExists(atPath: daemonPlistURL.path),
                  let data = try? Data(contentsOf: daemonPlistURL),
                  var plist = try? PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any],
                  let args = plist["ProgramArguments"] as? [String],
                  let currentExec = args.first {
            let needsPathHeal = !fm.isExecutableFile(atPath: currentExec)
                && currentExec != bundledBordersPath
                && fm.isExecutableFile(atPath: bundledBordersPath)
            let assocIDs = plist["AssociatedBundleIdentifiers"] as? [String]
            let needsAssocHeal = assocIDs?.contains(Self.appBundleIdentifier) != true

            if needsPathHeal {
                try? writeDaemonLaunchAgentPlist(config)
            } else if needsAssocHeal {
                plist["AssociatedBundleIdentifiers"] = [Self.appBundleIdentifier]
                if let updated = try? PropertyListSerialization.data(fromPropertyList: plist, format: .xml, options: 0) {
                    try? updated.write(to: daemonPlistURL, options: .atomic)
                }
            }

            if needsPathHeal || needsAssocHeal {
                let plistPath = daemonPlistURL.path
                changeService {
                    await self.registerAppBundleWithLaunchServices()
                    if try await self.jobInfoAsync(Self.legacyDaemonAgentLabel) != nil {
                        try await self.launchctlAsync(["bootout", "gui/\(uid)/\(Self.legacyDaemonAgentLabel)"])
                    }
                    try await self.launchctlAsync(["bootstrap", self.domain, plistPath])
                    self.refreshSystemStatus()
                }
            }
        }

        refreshSystemStatus()
        migrateBundledAgentIfNeeded()
    }

    private func registerAppBundleWithLaunchServices() async {
        let lsregister = "/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister"
        guard FileManager.default.isExecutableFile(atPath: lsregister) else { return }

        let candidates: [URL] = [
            Bundle.main.bundleURL,
            URL(fileURLWithPath: "/Applications/JankyBorders Studio.app")
        ]
        for url in candidates where url.pathExtension == "app" && FileManager.default.fileExists(atPath: url.path) {
            do { try await CommandOutput.runAsync(lsregister, ["-f", url.path]).checked("Register app") }
            catch { report(error) }
            break
        }
    }

    static func executablePath(forPID pid: Int32) -> String? {
        var buffer = [CChar](repeating: 0, count: Int(MAXPATHLEN) * 4)
        let length = proc_pidpath(pid, &buffer, UInt32(buffer.count))
        guard length > 0 else { return nil }
        return String(cString: buffer)
    }

    nonisolated static func processStartTime(forPID pid: Int32) -> Date? {
        var info = kinfo_proc()
        var size = MemoryLayout<kinfo_proc>.stride
        var mib: [Int32] = [CTL_KERN, KERN_PROC, KERN_PROC_PID, pid]
        guard sysctl(&mib, UInt32(mib.count), &info, &size, nil, 0) == 0, size > 0 else {
            return nil
        }
        let tv = info.kp_proc.p_un.__p_starttime
        let seconds = TimeInterval(tv.tv_sec) + TimeInterval(tv.tv_usec) / 1_000_000.0
        guard seconds > 0 else { return nil }
        return Date(timeIntervalSince1970: seconds)
    }

    private func restartOutdatedBundledDaemonIfNeeded() {
        guard ProcessInfo.processInfo.environment["XCTestConfigurationFilePath"] == nil else { return }
        guard case .runningBundled(let pid, let runningPath) = daemonState else { return }
        let stdRunning = (runningPath as NSString).standardizingPath
        let stdBundled = (bundledBordersPath as NSString).standardizingPath
        guard stdRunning == stdBundled,
              let attrs = try? FileManager.default.attributesOfItem(atPath: bundledBordersPath),
              let modDate = attrs[.modificationDate] as? Date,
              let procStart = Self.processStartTime(forPID: pid) else {
            return
        }
        if modDate.timeIntervalSince(procStart) > 1.0 {
            restartBundledDaemon()
        }
    }

    nonisolated static func isBundledBordersExecutablePath(_ path: String, expectedBundledPath: String) -> Bool {
        let stdPath = (path as NSString).standardizingPath
        let stdExpected = (expectedBundledPath as NSString).standardizingPath
        if !stdPath.isEmpty && stdPath == stdExpected { return true }
        let url = URL(fileURLWithPath: stdPath)
        guard url.lastPathComponent == "borders", stdPath.hasSuffix(".app/Contents/MacOS/borders") else { return false }
        let app = url.deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        return Bundle(url: app)?.bundleIdentifier == "com.rhpt.JankyBordersStudio"
    }

    private func helperStatus(request: Int32 = 0) -> (pid: Int32, trusted: Bool, ax: Bool)? {
        guard let port = CFMessagePortCreateRemote(nil, "com.rhpt.JankyBordersStudio.engine-status" as CFString) else { return nil }
        var reply: Unmanaged<CFData>?
        let status = CFMessagePortSendRequest(port, request, nil, 0.15, 0.15, "StudioEngineReply" as CFString, &reply)
        guard status == kCFMessagePortSuccess, let data = reply?.takeRetainedValue() else { return nil }
        let parts = String(decoding: data as Data, as: UTF8.self).split(separator: " ")
        guard parts.count == 3, let pid = Int32(parts[0]), pid > 0 else { return nil }
        return (pid, parts[1] == "1", parts[2] == "1")
    }

    nonisolated static func listedPIDs(_ buffer: [Int32], returned: Int32) -> ArraySlice<Int32> {
        buffer.prefix(max(0, Int(returned)))
    }

    private func inspectRunningDaemon() -> DaemonRunState {
        let status = helperStatus()
        axTrusted = nil
        engineUsesAX = false
        observedStart = nil
        engineJob = nil

        func classify(_ pid: Int32, job: String? = nil) -> DaemonRunState? {
            guard pid > 0, let path = Self.executablePath(forPID: pid),
                  URL(fileURLWithPath: path).lastPathComponent == "borders",
                  let start = Self.processStartTime(forPID: pid) else { return nil }
            observedStart = start
            engineJob = job
            if status?.pid == pid {
                axTrusted = status?.trusted
                engineUsesAX = status?.ax == true && status?.trusted == true
            }
            if Self.isBundledBordersExecutablePath(path, expectedBundledPath: bundledBordersPath) {
                return .runningBundled(pid: pid, path: path)
            }
            return .runningExternal(pid: pid, path: path, isHomebrewService: job == Self.homebrewAgentLabel)
        }
        if let status, let state = classify(status.pid) { return state }
        if let direct = managedProcess, direct.isRunning, let state = classify(direct.processIdentifier) { return state }

        // Older engines lack the status endpoint. A process name only identifies
        // candidates. Confirm ownership via launchd or a WindowServer surface.
        var pids = [Int32](repeating: 0, count: max(64, Int(proc_listallpids(nil, 0)) + 64))
        let bytes = Int32(pids.count * MemoryLayout<Int32>.stride)
        let count = proc_listallpids(&pids, bytes)
        guard count > 0 else { return .unverified }
        let candidates = Self.listedPIDs(pids, returned: count).filter { pid in
            guard pid > 0, let path = Self.executablePath(forPID: pid) else { return false }
            return path.hasSuffix("/borders")
        }
        guard !candidates.isEmpty else { return .stopped }
        for label in [Self.daemonAgentLabel, Self.legacyDaemonAgentLabel, Self.homebrewAgentLabel] {
            if let pid = jobPID(label), candidates.contains(pid), let state = classify(pid, job: label) { return state }
        }
        let windows = CGWindowListCopyWindowInfo(.optionAll, kCGNullWindowID) as? [[String: Any]] ?? []
        let owners = Set(windows.compactMap { $0[kCGWindowOwnerPID as String] as? Int32 })
        let visibleEngines = candidates.filter { owners.contains($0) }
        if visibleEngines.count == 1, let path = Self.executablePath(forPID: visibleEngines[0]) {
            let brewPaths = ["/opt/homebrew/bin/borders", "/usr/local/bin/borders"].map {
                URL(fileURLWithPath: $0).resolvingSymlinksInPath().path
            }
            if Self.isBundledBordersExecutablePath(path, expectedBundledPath: bundledBordersPath) || brewPaths.contains(path),
               let state = classify(visibleEngines[0]) { return state }
        }
        return .unverified
    }

    private func stopIdentifiedDaemon() async throws {
        let pid: Int32
        let path: String
        switch daemonState {
        case .stopped: return
        case .unverified: throw StudioError("Could not verify the running borders daemon.")
        case let .runningBundled(id, executable), let .runningExternal(id, executable, _):
            pid = id
            path = executable
        }
        guard let start = observedStart, Self.executablePath(forPID: pid) == path,
              Self.processStartTime(forPID: pid) == start else {
            throw StudioError("The borders process changed. Refresh its status and retry.")
        }
        var job = engineJob
        if job == nil {
            for label in [Self.homebrewAgentLabel, Self.daemonAgentLabel, Self.legacyDaemonAgentLabel] {
                if await jobPIDAsync(label) == pid {
                    job = label
                    break
                }
            }
        }
        if let job, job == Self.homebrewAgentLabel || (job == Self.legacyDaemonAgentLabel && FileManager.default.fileExists(atPath: daemonPlistURL.path)) {
            guard await jobPIDAsync(job) == pid else { throw StudioError("The login service changed.") }
            try await launchctlAsync(["bootout", "\(domain)/\(job)"])
        } else {
            guard Self.executablePath(forPID: pid) == path, Self.processStartTime(forPID: pid) == start else {
                throw StudioError("The borders process changed before it could be stopped.")
            }
            guard kill(pid, SIGTERM) == 0 else { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .ESRCH) }
        }
        managedProcess = nil
        for _ in 0..<50 {
            if Self.processStartTime(forPID: pid) != start { return }
            try await Task.sleep(for: .milliseconds(100))
        }
        throw StudioError("Timed out waiting for the borders daemon to stop.")
    }

    private func changeService(_ operation: @escaping @MainActor () async throws -> Void) {
        guard !changingService else { return }
        changingService = true
        Task {
            defer { changingService = false }
            do { try await operation() }
            catch { refreshSystemStatus(); report(error) }
        }
    }

    // MARK: - Daemon Lifecycle Controls

    func startBundledDaemon() {
        changeService { try await self.startEngine() }
    }

    private func startEngine(restarting: Bool = false) async throws {
        let binPath = bundledBordersPath
        guard FileManager.default.isExecutableFile(atPath: binPath) else {
            showToast(icon: "exclamationmark.triangle.fill", text: "Bundled borders binary not found", isError: true)
            return
        }

        // Check approval, configuration and write access before interrupting
        // a working daemon, including an external engine being switched out.
        let agent = try bundledAgentStatus.launchLabel()
        let fileAgent = agent == nil && FileManager.default.fileExists(atPath: daemonPlistURL.path)
        if !restarting { refreshSystemStatus() }
        guard restarting || daemonState == .stopped else {
            report(StudioError("Start skipped. " + daemonState.statusLabel))
            return
        }
        if agent != nil {
            try saveBordersrcSilently(config)
        } else if fileAgent {
            try writeDaemonLaunchAgentPlist()
        } else {
            try config.validateFilters()
        }
        if restarting {
            try await stopIdentifiedDaemon()
            refreshSystemStatus()
            guard daemonState == .stopped else {
                throw StudioError("Restart skipped. " + daemonState.statusLabel)
            }
        }
        var launchError: Error?
        if let agent {
            // launchctl can report a rejected launch immediately or return
            // success before launchd records the job's exit reason.
            do { try await launchctlAsync(["kickstart", "\(domain)/\(agent)"]) }
            catch { launchError = error }
        } else if fileAgent {
            if try await jobInfoAsync(Self.legacyDaemonAgentLabel) == nil {
                try await launchctlAsync(["bootstrap", domain, daemonPlistURL.path])
            }
            try await launchctlAsync(["kickstart", "\(domain)/\(Self.legacyDaemonAgentLabel)"])
        } else {
            try launchDaemonProcessDirectly(binPath: binPath)
        }
        if try await waitForBundledDaemon() { return }

        // A rebuilt app can have a different signing category from the
        // registered service. Start this session directly if launchd rejects
        // the executable while retaining the existing login registration.
        if let agent, daemonState == .stopped,
           let info = try await jobInfoAsync(agent),
           let failure = Self.agentLaunchFailure(info) {
            try launchDaemonProcessDirectly(binPath: binPath)
            if try await waitForBundledDaemon() {
                showToast(icon: "exclamationmark.triangle.fill",
                          text: "Daemon running for this session. Login item reported a \(failure) error.",
                          isError: true)
                return
            }
        }
        if let launchError { throw launchError }
        throw StudioError("The bundled daemon did not start. " + daemonState.statusLabel)
    }

    nonisolated static func agentLaunchFailure(_ info: String) -> String? {
        // EX_CONFIG can also indicate a configuration problem unrelated to signing.
        let lines = info.split(separator: "\n").map { $0.trimmingCharacters(in: .whitespaces) }
        if lines.contains("last exit reason = OS_REASON_CODESIGNING") { return "signing" }
        if lines.contains("last exit code = 78: EX_CONFIG") { return "configuration" }
        return nil
    }

    private func waitForBundledDaemon() async throws -> Bool {
        for _ in 0..<25 {
            try await Task.sleep(for: .milliseconds(100))
            refreshSystemStatus()
            if daemonState.isBundled {
                showToast(icon: "power", text: daemonState.statusLabel)
                return true
            }
        }
        return false
    }

    private func launchDaemonProcessDirectly(binPath: String) throws {
        try config.validateFilters()
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: binPath)
        proc.arguments = ["--start-only"] + config.cliArguments()
        proc.standardInput = FileHandle.nullDevice
        proc.standardOutput = FileHandle.nullDevice
        proc.standardError = FileHandle.nullDevice
        try proc.run()
        managedProcess = proc
    }

    func stopDaemon() {
        changeService {
            try await self.stopIdentifiedDaemon()
            self.refreshSystemStatus()
            self.showToast(icon: "stop.circle.fill", text: self.daemonState.statusLabel)
        }
    }

    func restartBundledDaemon() {
        changeService { try await self.startEngine(restarting: true) }
    }

    func switchFromExternalToBundledDaemon() {
        restartBundledDaemon()
    }

    // MARK: - Live Apply & Config Persistence

    func scheduleLiveApply() {
        liveApplyWorkItem?.cancel()
        let snapshot = config
        let work = DispatchWorkItem { [weak self] in
            Task { @MainActor in
                self?.applyConfigurationNow(snapshot, showConfirmation: false)
            }
        }
        liveApplyWorkItem = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.06, execute: work)
    }

    func applyConfigurationNow(_ targetConfig: BordersConfiguration? = nil, showConfirmation: Bool = true) {
        let activeConfig = targetConfig ?? config
        do { try activeConfig.validateFilters() } catch { report(error); return }
        let args = activeConfig.cliArguments()

        do {
            if autoSaveBordersrc || daemonLoginEnabled { try saveBordersrcSilently(activeConfig) }
            if !hasBundledDaemonPlist && FileManager.default.fileExists(atPath: daemonPlistURL.path) {
                try writeDaemonLaunchAgentPlist(activeConfig)
            }
        } catch { report(error) }

        refreshSystemStatus()
        if daemonState == .stopped && showConfirmation { startBundledDaemon(); return }
        sendDaemonArguments(args, confirmation: showConfirmation ? "Applied live to borders" : nil)
    }

    func saveToBordersrc() {
        do {
            let file = BordersrcFile(home: FileManager.default.homeDirectoryForCurrentUser)
            let source = try file.unmanaged()
            if let source {
                let alert = NSAlert()
                alert.messageText = "Let Studio manage the startup configuration?"
                alert.informativeText = "Studio will back up \(source.path) before writing \(file.primary.path). The daemon will run the new file at login."
                alert.addButton(withTitle: "Back Up and Save")
                alert.addButton(withTitle: "Cancel")
                guard alert.runModal() == .alertFirstButtonReturn else { return }
            }
            try saveBordersrcSilently(config, replacing: source)
            if !hasBundledDaemonPlist && FileManager.default.fileExists(atPath: daemonPlistURL.path) {
                try writeDaemonLaunchAgentPlist(config)
            }
            showToast(icon: "square.and.arrow.down.fill", text: "Saved ~/.config/borders/bordersrc")
        } catch {
            showToast(icon: "xmark.octagon.fill", text: "Save failed: \(error.localizedDescription)", isError: true)
        }
    }

    private func saveBordersrcSilently(_ cfg: BordersConfiguration, replacing source: URL? = nil) throws {
        try cfg.validateFilters()
        let file = BordersrcFile(home: FileManager.default.homeDirectoryForCurrentUser)
        let protectedFile = try file.write(cfg.bordersrcContent(preferredBinaryPath: bundledBordersPath), replacing: source)
        if let protectedFile {
            configFileNotice = "Live changes apply to this session. At login, borders reads \(protectedFile.path). Use Save to back it up and let Studio manage the file."
            if source != nil { throw StudioError("The startup configuration changed. Choose Save again.") }
        } else {
            configFileNotice = nil
        }
    }

    func reloadFromBordersrc() {
        guard let content = Self.readExistingBordersrc(),
              let imported = BordersConfiguration.parseBordersrc(content) else {
            showToast(icon: "doc.questionmark", text: "No valid options found in bordersrc", isError: true)
            return
        }
        setConfigWithoutSuppression(imported)
        showToast(icon: "arrow.clockwise.circle.fill", text: "Imported ~/.config/borders/bordersrc")
    }

    func importBordersrcFile(from url: URL) -> Bool {
        guard let content = try? String(contentsOf: url, encoding: .utf8),
              let imported = BordersConfiguration.parseBordersrc(content) else {
            showToast(icon: "exclamationmark.triangle.fill", text: "Could not parse dropped config file", isError: true)
            return false
        }
        config = imported
        showToast(icon: "tray.and.arrow.down.fill", text: "Imported \(url.lastPathComponent)")
        return true
    }

    func copyCLICommand() {
        do { try config.validateFilters() } catch { report(error); return }
        let cmd = config.shellCommand(binaryPath: "borders")
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(cmd, forType: .string)
        showToast(icon: "doc.on.doc.fill", text: "Copied CLI command to clipboard")
    }

    private func setConfigWithoutSuppression(_ newConfig: BordersConfiguration) {
        config = newConfig
    }

    private func persistDraftConfig() {
        if let data = try? JSONEncoder().encode(config) {
            UserDefaults.standard.set(data, forKey: draftDefaultsKey)
        }
    }

    private static func readExistingBordersrc() -> String? {
        let home = FileManager.default.homeDirectoryForCurrentUser
        let primary = home.appendingPathComponent(".config/borders/bordersrc")
        if let text = try? String(contentsOf: primary, encoding: .utf8) {
            return text
        }
        let fallback = home.appendingPathComponent(".bordersrc")
        return try? String(contentsOf: fallback, encoding: .utf8)
    }

    // MARK: - Launch at Login (SMAppService / LaunchAgents)

    func setDaemonLaunchAtLogin(_ enabled: Bool) {
        changeService { try await self.changeLoginRegistration(enabled) }
    }

    private func changeLoginRegistration(_ enabled: Bool) async throws {
        if enabled {
            if daemonState == .unverified { throw StudioError("Verify the running daemon before switching login services.") }
            if hasBundledDaemonPlist {
                // Registration can fail or require approval. Leave the current
                // engine running until launchd can take over from it.
                let previous = daemonState
                let previousStart = observedStart
                try await enableBundledAgent()
                if daemonService.status == .enabled, let pid = previous.pid,
                   let job = try await jobInfoAsync(Self.daemonAgentLabel),
                   Self.jobPID(in: job) != pid {
                    refreshSystemStatus()
                    if daemonState == previous && observedStart == previousStart {
                        try await startEngine(restarting: true)
                        return
                    }
                }
            } else {
                try writeDaemonLaunchAgentPlist()
                if daemonState.isRunning { try await stopIdentifiedDaemon() }
                if try await jobInfoAsync(Self.legacyDaemonAgentLabel) == nil { try await launchctlAsync(["bootstrap", domain, daemonPlistURL.path]) }
            }
        } else {
            // If either removal fails, do not leave a legacy registration
            // behind that could cause the timer to register v2 again.
            if legacyDaemonService.status == .enabled || legacyDaemonService.status == .requiresApproval { try await legacyDaemonService.unregister() }
            if daemonService.status == .enabled || daemonService.status == .requiresApproval { try await daemonService.unregister() }
            if FileManager.default.fileExists(atPath: daemonPlistURL.path) {
                if try await jobInfoAsync(Self.legacyDaemonAgentLabel) != nil { try await launchctlAsync(["bootout", "\(domain)/\(Self.legacyDaemonAgentLabel)"]) }
                try FileManager.default.removeItem(at: daemonPlistURL)
            }
            if FileManager.default.fileExists(atPath: migration.recovery.path) {
                try FileManager.default.moveItem(at: migration.recovery, to: migration.recovery.appendingPathExtension("disabled-\(UUID().uuidString)"))
            }
        }
        refreshSystemStatus()
        if daemonLoginRequiresApproval {
            showToast(icon: "exclamationmark.shield.fill", text: "Awaiting approval in Login Items")
            SMAppService.openSystemSettingsLoginItems()
        } else {
            showToast(icon: "power", text: daemonLoginEnabled ? "Enabled Borders Daemon at Login" : "Removed Borders Daemon from Login")
        }
    }

    private func writeDaemonLaunchAgentPlist(_ cfg: BordersConfiguration? = nil) throws {
        let activeConfig = cfg ?? config
        try activeConfig.validateFilters()
        let binPath = bundledBordersPath
        let binDir = (binPath as NSString).deletingLastPathComponent
        let logDir = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Logs/JankyBorders")
        try FileManager.default.createDirectory(at: logDir, withIntermediateDirectories: true)
        try FileManager.default.createDirectory(at: launchAgentsDir, withIntermediateDirectories: true)

        var programArgs = [binPath]
        programArgs.append(contentsOf: activeConfig.cliArguments())

        let plistDict: [String: Any] = [
            "AssociatedBundleIdentifiers": [Self.appBundleIdentifier],
            "Label": Self.legacyDaemonAgentLabel,
            "ProgramArguments": programArgs,
            "EnvironmentVariables": [
                "LANG": "en_US.UTF-8",
                "PATH": "\(binDir):/opt/homebrew/bin:/opt/homebrew/sbin:/usr/bin:/bin:/usr/sbin:/sbin"
            ],
            "RunAtLoad": true,
            "KeepAlive": true,
            "ProcessType": "Interactive",
            "LimitLoadToSessionType": ["Aqua"],
            "StandardOutPath": logDir.appendingPathComponent("borders.out.log").path,
            "StandardErrorPath": logDir.appendingPathComponent("borders.err.log").path
        ]

        let data = try PropertyListSerialization.data(fromPropertyList: plistDict, format: .xml, options: 0)
        try data.write(to: daemonPlistURL, options: .atomic)
    }

    // MARK: - Accessibility Permissions

    func requestAccessibilityPermission() {
        _ = helperStatus(request: 2)
        if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") {
            NSWorkspace.shared.open(url)
        }
    }

    // MARK: - Presets Management

    func applyPreset(_ preset: BorderPreset) {
        config = preset.config
        applyConfigurationNow(preset.config, showConfirmation: false)
        showToast(icon: "sparkles", text: "Applied \"\(preset.name)\"")
    }

    func saveCurrentAsPreset(name: String, subtitle: String) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return }
        let preset = BorderPreset(
            id: UUID().uuidString,
            name: trimmed,
            subtitle: subtitle.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty
                ? "Custom saved preset"
                : subtitle.trimmingCharacters(in: .whitespacesAndNewlines),
            isBuiltIn: false,
            config: config
        )
        customPresets.insert(preset, at: 0)
        persistCustomPresets()
        showToast(icon: "bookmark.fill", text: "Saved preset \"\(trimmed)\"")
    }

    func deleteCustomPreset(_ preset: BorderPreset) {
        customPresets.removeAll { $0.id == preset.id }
        persistCustomPresets()
        showToast(icon: "trash", text: "Deleted preset \"\(preset.name)\"")
    }

    private func persistCustomPresets() {
        if let data = try? JSONEncoder().encode(customPresets) {
            UserDefaults.standard.set(data, forKey: presetsDefaultsKey)
        }
    }

    // MARK: - App Filter Helpers

    func addFilterApp(_ name: String, toBlacklist: Bool) {
        let trimmed = name.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return }
        guard !trimmed.contains(",") else {
            report(StudioError("App filter entries cannot contain a comma."))
            return
        }
        if toBlacklist {
            if !config.blacklist.contains(trimmed) {
                config.blacklist.append(trimmed)
            }
        } else {
            if !config.whitelist.contains(trimmed) {
                config.whitelist.append(trimmed)
            }
        }
    }

    func removeFilterApp(_ name: String, fromBlacklist: Bool) {
        if fromBlacklist {
            config.blacklist.removeAll { $0 == name }
        } else {
            config.whitelist.removeAll { $0 == name }
        }
    }

    nonisolated static func appFilterName(_ url: URL) -> String? {
        guard url.pathExtension == "app" else { return nil }
        if let identifier = Bundle(url: url)?.bundleIdentifier, !identifier.isEmpty { return "bundle:" + identifier }
        return url.lastPathComponent
    }

    // MARK: - Open Windows & Per-Window Overrides (apply-to=<wid>)

    func refreshOpenWindows() {
        let options: CGWindowListOption = [.optionOnScreenOnly, .excludeDesktopElements]
        guard let infoList = CGWindowListCopyWindowInfo(options, kCGNullWindowID) as? [[String: Any]] else {
            openWindows = []
            return
        }

        let ownPID = ProcessInfo.processInfo.processIdentifier
        var results: [OpenWindowInfo] = []
        var seen = Set<UInt32>()

        for entry in infoList {
            guard
                let layer = entry[kCGWindowLayer as String] as? Int, layer == 0,
                let widNum = entry[kCGWindowNumber as String] as? UInt32, widNum > 0,
                let ownerPID = entry[kCGWindowOwnerPID as String] as? Int32, ownerPID != ownPID,
                let ownerName = entry[kCGWindowOwnerName as String] as? String, !ownerName.isEmpty
            else { continue }

            if ownerName == "borders" || ownerName == "Window Server" { continue }
            guard !seen.contains(widNum) else { continue }
            seen.insert(widNum)

            let title = (entry[kCGWindowName as String] as? String) ?? ""
            var boundsLabel = ""
            if let boundsDict = entry[kCGWindowBounds as String] as? [String: CGFloat],
               let w = boundsDict["Width"], let h = boundsDict["Height"] {
                if w < 80 || h < 60 { continue }
                boundsLabel = "\(Int(w))×\(Int(h))"
            }

            results.append(OpenWindowInfo(
                wid: widNum,
                appName: ownerName,
                windowTitle: title,
                boundsDescription: boundsLabel
            ))
        }
        openWindows = results
    }

    private func windowOwners() -> [UInt32: Int32]? {
        guard let windows = CGWindowListCopyWindowInfo(.optionAll, kCGNullWindowID) as? [[String: Any]] else { return nil }
        var owners: [UInt32: Int32] = [:]
        for window in windows {
            if let wid = window[kCGWindowNumber as String] as? UInt32,
               let pid = window[kCGWindowOwnerPID as String] as? Int32 { owners[wid] = pid }
        }
        return owners
    }

    private func reconcileWindowOverrides() {
        guard !windowOverrides.isEmpty, let owners = windowOwners() else { return }
        let valid = windowOverrides.filter { pin in
            guard let pid = owners[pin.wid], let start = pin.ownerStarted else { return false }
            return pid == pin.ownerPID && Self.processStartTime(forPID: pid) == start
        }
        if valid.count != windowOverrides.count {
            windowOverrides = valid
            persistWindowOverrides()
        }
    }

    func applyWindowOverride(_ proposed: WindowOverrideConfig) {
        refreshSystemStatus()
        guard daemonState.isRunning else { report(StudioError("Override skipped. " + daemonState.statusLabel)); return }
        guard let pid = windowOwners()?[proposed.wid], let start = Self.processStartTime(forPID: pid),
              proposed.ownerPID == nil || (proposed.ownerPID == pid && proposed.ownerStarted == start) else {
            report(StudioError("The selected window is no longer available."))
            return
        }
        var pin = proposed
        pin.ownerPID = pid
        pin.ownerStarted = start
        sendDaemonArguments(pin.cliArguments(), confirmation: "Applied override to window #\(pin.wid)") {
            self.windowOverrides.removeAll { $0.wid == pin.wid }
            self.windowOverrides.insert(pin, at: 0)
            self.persistWindowOverrides()
        }
    }

    func removeWindowOverride(_ pin: WindowOverrideConfig) {
        let forget = {
            self.windowOverrides.removeAll { $0.wid == pin.wid }
            self.persistWindowOverrides()
        }
        if daemonState == .stopped {
            forget()
            showToast(icon: "checkmark.circle", text: "Removed saved override for window #\(pin.wid)")
            return
        }
        var arguments = ["reset-override=\(pin.wid)"]
        if let pid = pin.ownerPID { arguments.append("owner-pid=\(pid)") }
        sendDaemonArguments(arguments, confirmation: "Cleared override on window #\(pin.wid)", delivered: forget)
    }

    private func reapplyAllWindowOverrides() {
        guard !windowOverrides.isEmpty, let owners = windowOwners() else { return }
        for pin in windowOverrides {
            guard let pid = owners[pin.wid], pid == pin.ownerPID, let start = pin.ownerStarted,
                  Self.processStartTime(forPID: pid) == start else { continue }
            sendDaemonArguments(pin.cliArguments())
        }
    }

    private func persistWindowOverrides() {
        if let data = try? JSONEncoder().encode(windowOverrides) {
            UserDefaults.standard.set(data, forKey: overridesDefaultsKey)
        }
    }

    private func sendDaemonArguments(_ args: [String], confirmation: String? = nil,
                                     delivered: (@MainActor () -> Void)? = nil) {
        guard daemonState.isRunning else {
            report(StudioError("Live update skipped. " + daemonState.statusLabel))
            return
        }
        let path = bundledBordersPath
        updateQueue.async {
            do {
                try CommandOutput.run(path, ["--update-only"] + args).checked("Send live settings")
                DispatchQueue.main.async {
                    delivered?()
                    if let confirmation { self.showToast(icon: "checkmark.circle", text: confirmation) }
                }
            } catch { Task { @MainActor in self.refreshSystemStatus(); self.report(error) } }
        }
    }

    // MARK: - Interactive Focus Fade Preview

    func simulateFocusSwitch() {
        fadeAnimationTimer?.invalidate()
        let nextTarget = (previewFocusedIndex == 0) ? 1 : 0
        previewFocusedIndex = nextTarget

        let durationMs = config.fadeDuration
        guard durationMs > 5 else {
            previewFocusProgress = (nextTarget == 0) ? 1.0 : 0.0
            return
        }

        let startProgress = previewFocusProgress
        let endProgress = (nextTarget == 0) ? 1.0 : 0.0
        let startTime = CACurrentMediaTime()
        let durationSec = durationMs / 1000.0

        fadeAnimationTimer = Timer.scheduledTimer(withTimeInterval: 1.0 / 60.0, repeats: true) { [weak self] timer in
            Task { @MainActor in
                guard let self else {
                    timer.invalidate()
                    return
                }
                let elapsed = CACurrentMediaTime() - startTime
                let rawT = min(1.0, max(0.0, elapsed / durationSec))
                // Match border.c smoothstep easing: t * t * (3 - 2*t)
                let smooth = rawT * rawT * (3.0 - 2.0 * rawT)
                self.previewFocusProgress = startProgress + (endProgress - startProgress) * smooth
                if rawT >= 1.0 {
                    self.previewFocusProgress = endProgress
                    timer.invalidate()
                }
            }
        }
    }

    // MARK: - Toast Feedback

    func showToast(icon: String, text: String, isError: Bool = false) {
        let msg = ToastMessage(icon: icon, text: text, isError: isError)
        withAnimation(.spring(response: 0.3, dampingFraction: 0.78)) {
            toast = msg
        }
        let msgID = msg.id
        DispatchQueue.main.asyncAfter(deadline: .now() + 2.4) { [weak self] in
            guard let self, self.toast?.id == msgID else { return }
            withAnimation(.easeOut(duration: 0.22)) {
                self.toast = nil
            }
        }
    }

}
