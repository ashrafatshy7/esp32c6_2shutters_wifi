import ExpoModulesCore
import Foundation
import NetworkExtension

// Native helpers the app's pairing flow needs and React Native has no module for:
//  * ESPTouch V2 (EZ mode) with Espressif's official implementation (vendor/ESPTouchV2),
//    AES-encrypted with the device's own key.
//  * mDNS browsing (_smarthome._tcp) with TXT records.
//  * Joining / forgetting the device's protected access point (NEHotspotConfiguration).
public class SmarthomeNativeModule: Module {
  private var esptouch: EsptouchSession?
  private let browser = MdnsBrowser()

  public func definition() -> ModuleDefinition {
    Name("SmarthomeNative")

    Events("onEsptouchResult", "onEsptouchStopped", "onEsptouchError", "onServiceFound", "onServiceLost")

    OnCreate {
      self.browser.onFound = { [weak self] service in self?.sendEvent("onServiceFound", service) }
      self.browser.onLost = { [weak self] name in self?.sendEvent("onServiceLost", ["name": name]) }
    }

    OnDestroy {
      self.esptouch?.stop()
      self.browser.stop()
    }

    // ssid / password as UTF-8, bssid "aa:bb:cc:dd:ee:ff" (or empty), aesKey 16 characters,
    // reservedDataHex up to 64 bytes (the app's session id).
    AsyncFunction("esptouchStart") { (ssid: String, bssid: String, password: String, aesKey: String, reservedDataHex: String) in
      guard aesKey.utf8.count == 16 else { throw InvalidArgument("aesKey must be 16 characters") }
      guard let ssidData = ssid.data(using: .utf8), ssidData.count >= 1, ssidData.count <= 32 else {
        throw InvalidArgument("ssid must be 1 to 32 bytes")
      }
      guard let passwordData = password.data(using: .utf8), passwordData.count <= 64 else {
        throw InvalidArgument("password must be at most 64 bytes")
      }
      guard let reserved = Data(hex: reservedDataHex), reserved.count <= 64 else {
        throw InvalidArgument("reservedDataHex must be hex of at most 64 bytes")
      }
      self.esptouch?.stop()
      let request = ESPProvisioningRequest()
      request.ssid = ssidData
      request.bssid = Data(mac: bssid) ?? Data(count: 6)
      request.password = passwordData
      request.reservedData = reserved
      request.aesKey = aesKey
      request.securityVer = 2  // SECURITY_V2: AES-128 with the device key
      let session = EsptouchSession(
        onResult: { [weak self] address, bssid in
          self?.sendEvent("onEsptouchResult", ["address": address, "bssid": bssid])
        },
        onStop: { [weak self] in self?.sendEvent("onEsptouchStopped", [:]) },
        onError: { [weak self] message in self?.sendEvent("onEsptouchError", ["message": message]) }
      )
      self.esptouch = session
      session.start(request)
    }

    Function("esptouchStop") {
      self.esptouch?.stop()
      self.esptouch = nil
    }

    Function("mdnsStart") { (type: String) in
      self.browser.start(type: type)
    }

    Function("mdnsStop") {
      self.browser.stop()
    }

    // Joins a WPA2 network (the device's access point) for this app session only.
    AsyncFunction("joinHotspot") { (ssid: String, password: String, promise: Promise) in
      let config = NEHotspotConfiguration(ssid: ssid, passphrase: password, isWEP: false)
      config.joinOnce = true
      NEHotspotConfigurationManager.shared.apply(config) { error in
        if let error = error as NSError? {
          if error.domain == NEHotspotConfigurationErrorDomain &&
              error.code == NEHotspotConfigurationError.alreadyAssociated.rawValue {
            promise.resolve("already")
            return
          }
          if error.domain == NEHotspotConfigurationErrorDomain &&
              error.code == NEHotspotConfigurationError.userDenied.rawValue {
            promise.reject("E_USER_DENIED", "The request to join the device network was declined")
            return
          }
          promise.reject("E_JOIN_FAILED", error.localizedDescription)
          return
        }
        promise.resolve("joined")
      }
    }

    // Removes the device network so the phone returns to its usual Wi-Fi.
    Function("forgetHotspot") { (ssid: String) in
      NEHotspotConfigurationManager.shared.removeConfiguration(forSSID: ssid)
    }

    // Android only (process network binding); nothing to do on iOS.
    Function("releaseNetworkBinding") {}
  }
}

final class InvalidArgument: GenericException<String> {
  override var reason: String { "Invalid argument: \(param)" }
}

// Wraps Espressif's provisioner (a shared singleton that calls back on background queues).
final class EsptouchSession: NSObject, ESPProvisionerDelegate {
  private let onResult: (String, String) -> Void
  private let onStop: () -> Void
  private let onError: (String) -> Void
  private var active = false

  init(onResult: @escaping (String, String) -> Void, onStop: @escaping () -> Void, onError: @escaping (String) -> Void) {
    self.onResult = onResult
    self.onStop = onStop
    self.onError = onError
  }

  func start(_ request: ESPProvisioningRequest) {
    active = true
    ESPProvisioner.share().startProvisioning(request, with: self)
  }

  func stop() {
    guard active else { return }
    active = false
    ESPProvisioner.share().stopProvisioning()
  }

  func onProvisioningStop() {
    active = false
    onStop()
  }

  func onProvisoningScanResult(_ result: ESPProvisioningResult) {
    onResult(result.address, result.bssid)
  }

  func onProvisioningError(_ exception: NSException) {
    onError(exception.reason ?? exception.name.rawValue)
  }
}

// Bonjour browsing with TXT records and IPv4 addresses.
final class MdnsBrowser: NSObject, NetServiceBrowserDelegate, NetServiceDelegate {
  var onFound: (([String: Any]) -> Void)?
  var onLost: ((String) -> Void)?
  private var browser: NetServiceBrowser?
  private var resolving: [NetService] = []

  func start(type: String) {
    DispatchQueue.main.async {
      self.stopNow()
      let b = NetServiceBrowser()
      b.delegate = self
      self.browser = b
      b.searchForServices(ofType: type, inDomain: "local.")
    }
  }

  func stop() {
    DispatchQueue.main.async { self.stopNow() }
  }

  private func stopNow() {
    browser?.stop()
    browser = nil
    resolving.forEach { $0.stop() }
    resolving.removeAll()
  }

  func netServiceBrowser(_ browser: NetServiceBrowser, didFind service: NetService, moreComing: Bool) {
    service.delegate = self
    resolving.append(service)
    service.resolve(withTimeout: 5)
  }

  func netServiceBrowser(_ browser: NetServiceBrowser, didRemove service: NetService, moreComing: Bool) {
    onLost?(service.name)
  }

  func netServiceDidResolveAddress(_ sender: NetService) {
    var txt: [String: String] = [:]
    if let data = sender.txtRecordData() {
      for (key, value) in NetService.dictionary(fromTXTRecord: data) {
        txt[key] = String(data: value, encoding: .utf8) ?? ""
      }
    }
    var addresses: [String] = []
    for data in sender.addresses ?? [] {
      data.withUnsafeBytes { (raw: UnsafeRawBufferPointer) in
        guard let sa = raw.baseAddress?.assumingMemoryBound(to: sockaddr.self), sa.pointee.sa_family == sa_family_t(AF_INET) else { return }
        var addr = raw.load(as: sockaddr_in.self).sin_addr
        var buf = [CChar](repeating: 0, count: Int(INET_ADDRSTRLEN))
        if inet_ntop(AF_INET, &addr, &buf, socklen_t(INET_ADDRSTRLEN)) != nil {
          addresses.append(String(cString: buf))
        }
      }
    }
    onFound?([
      "name": sender.name,
      "host": sender.hostName ?? "",
      "port": sender.port,
      "addresses": addresses,
      "txt": txt,
    ])
    resolving.removeAll { $0 === sender }
  }

  func netService(_ sender: NetService, didNotResolve errorDict: [String: NSNumber]) {
    resolving.removeAll { $0 === sender }
  }
}

extension Data {
  init?(hex: String) {
    if hex.count % 2 != 0 { return nil }
    var bytes = [UInt8]()
    var index = hex.startIndex
    while index < hex.endIndex {
      let next = hex.index(index, offsetBy: 2)
      guard let b = UInt8(hex[index..<next], radix: 16) else { return nil }
      bytes.append(b)
      index = next
    }
    self.init(bytes)
  }

  init?(mac: String) {
    let parts = mac.split(separator: ":")
    guard parts.count == 6 else { return nil }
    var bytes = [UInt8]()
    for p in parts {
      guard let b = UInt8(p, radix: 16) else { return nil }
      bytes.append(b)
    }
    self.init(bytes)
  }
}
