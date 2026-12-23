import Flutter
import UIKit
import EventKit
import AVFoundation

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  private let calendarStore = EKEventStore()
  private let bridgeChannelName = "store.chotdiy.nemo/phone_bridge"
  private var previewPlayer: AVAudioPlayer?
  private let speechSynth = AVSpeechSynthesizer()

  override func application(
    _ application: UIApplication,
    didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?
  ) -> Bool {
    return super.application(application, didFinishLaunchingWithOptions: launchOptions)
  }

  private func readCalendar(reminders: Bool, result: @escaping FlutterResult) {
    let type: EKEntityType = reminders ? .reminder : .event
    // Only read after the user requests an import; EventKit owns the account credentials.
    let completion: (Bool, Error?) -> Void = { [weak self] granted, error in
      DispatchQueue.main.async {
        guard let self = self else { result(FlutterError(code: "UNAVAILABLE", message: nil, details: nil)); return }
        guard granted, error == nil else {
          result(FlutterError(code: "PERMISSION", message: "Calendar access denied", details: nil)); return
        }
        let start = Date()
        let end = start.addingTimeInterval(7 * 86400)
        func row(_ id: String, _ title: String?, _ calendar: EKCalendar, _ date: Date, _ allDay: Bool, _ recurring: Bool = false) -> [String: Any] {
          return ["id": id, "title": title ?? "", "calendar": calendar.title,
                  "source": calendar.source.title, "start_ms": Int64(date.timeIntervalSince1970 * 1000),
                  "all_day": allDay, "recurring": recurring]
        }
        if reminders {
          let predicate = self.calendarStore.predicateForIncompleteReminders(withDueDateStarting: start, ending: end, calendars: nil)
          self.calendarStore.fetchReminders(matching: predicate) { items in
            guard let items = items else {
              DispatchQueue.main.async { result(FlutterError(code: "READ", message: "Cannot read reminders", details: nil)) }; return
            }
            let rows = items.compactMap { item -> [String: Any]? in
              guard let components = item.dueDateComponents,
                    let date = components.date ?? Calendar.current.date(from: components) else { return nil }
              return row(item.calendarItemIdentifier, item.title, item.calendar, date, components.hour == nil)
            }
            DispatchQueue.main.async { result(rows) }
          }
        } else {
          DispatchQueue.global(qos: .userInitiated).async {
            let predicate = self.calendarStore.predicateForEvents(withStart: start, end: end, calendars: nil)
            let rows = self.calendarStore.events(matching: predicate).map { item in
              row(item.calendarItemIdentifier, item.title, item.calendar, item.startDate, item.isAllDay, item.hasRecurrenceRules)
            }
            DispatchQueue.main.async { result(rows) }
          }
        }
      }
    }
    if #available(iOS 17.0, *) {
      if reminders { calendarStore.requestFullAccessToReminders(completion: completion) }
      else { calendarStore.requestFullAccessToEvents(completion: completion) }
    } else {
      calendarStore.requestAccess(to: type, completion: completion)
    }
  }

  func didInitializeImplicitFlutterEngine(_ engineBridge: FlutterImplicitEngineBridge) {
    GeneratedPluginRegistrant.register(with: engineBridge.pluginRegistry)
    if let registrar = engineBridge.pluginRegistry.registrar(forPlugin: "NemoPhoneBridge") {
      let channel = FlutterMethodChannel(
        name: bridgeChannelName,
        binaryMessenger: registrar.messenger()
      )
      channel.setMethodCallHandler { call, result in
        switch call.method {
        case "readCalendar":
          let arguments = call.arguments as? [String: Any]
          self.readCalendar(reminders: arguments?["reminders"] as? Bool == true, result: result)
        case "openBluetoothSettings":
          if let url = URL(string: UIApplication.openSettingsURLString) {
            DispatchQueue.main.async {
              UIApplication.shared.open(url, options: [:], completionHandler: nil)
            }
          }
          result(nil)
        case "configureBridge", "mediaControl":
          // On iOS, notifications and playback sync run over BLE ANCS/AMS directly in Deskbot-2 firmware.
          result(nil)
        case "playAudioBytes":
          guard let args = call.arguments as? [String: Any],
                let typed = args["bytes"] as? FlutterStandardTypedData else {
            result(FlutterError(code: "INVALID_AUDIO", message: "Missing audio bytes", details: nil))
            return
          }
          self.speechSynth.stopSpeaking(at: .immediate)
          self.previewPlayer?.stop()
          do {
            try AVAudioSession.sharedInstance().setCategory(.playback, mode: .default)
            try AVAudioSession.sharedInstance().setActive(true)
            let player = try AVAudioPlayer(data: typed.data)
            player.prepareToPlay()
            player.play()
            self.previewPlayer = player
            result(true)
          } catch {
            result(FlutterError(code: "PLAY_FAILED", message: error.localizedDescription, details: nil))
          }
        case "speakPreview":
          guard let args = call.arguments as? [String: Any],
                let text = args["text"] as? String, !text.isEmpty else {
            result(FlutterError(code: "INVALID_TEXT", message: "Missing preview text", details: nil))
            return
          }
          let language = (args["language"] as? String) ?? "vi-VN"
          let pitch = (args["pitch"] as? NSNumber)?.floatValue ?? 1.0
          let rate = (args["rate"] as? NSNumber)?.floatValue ?? 0.5
          self.previewPlayer?.stop()
          self.speechSynth.stopSpeaking(at: .immediate)
          do {
            try AVAudioSession.sharedInstance().setCategory(.playback, mode: .spokenAudio)
            try AVAudioSession.sharedInstance().setActive(true)
          } catch {
            // Keep attempting speech synthesis even if session activation warns.
          }
          let utterance = AVSpeechUtterance(string: text)
          utterance.voice = AVSpeechSynthesisVoice(language: language)
          utterance.pitchMultiplier = max(0.5, min(2.0, pitch))
          utterance.rate = max(AVSpeechUtteranceMinimumSpeechRate, min(AVSpeechUtteranceMaximumSpeechRate, rate))
          self.speechSynth.speak(utterance)
          result(true)
        case "stopPreviewAudio":
          self.previewPlayer?.stop()
          self.speechSynth.stopSpeaking(at: .immediate)
          result(nil)
        default:
          result(FlutterMethodNotImplemented)
        }
      }
    }
  }
}
