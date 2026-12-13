import Flutter
import UIKit

@main
@objc class AppDelegate: FlutterAppDelegate, FlutterImplicitEngineDelegate {
  private let bridgeChannelName = "store.chotdiy.nemo/phone_bridge"

  override func application(
    _ application: UIApplication,
    didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?
  ) -> Bool {
    return super.application(application, didFinishLaunchingWithOptions: launchOptions)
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
        default:
          result(FlutterMethodNotImplemented)
        }
      }
    }
  }
}
