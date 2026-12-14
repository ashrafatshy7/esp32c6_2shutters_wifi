package expo.modules.smarthomenative

import android.content.Context
import android.net.ConnectivityManager
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Handler
import android.os.Looper
import com.espressif.iot.esptouch2.provision.EspProvisioner
import com.espressif.iot.esptouch2.provision.EspProvisioningListener
import com.espressif.iot.esptouch2.provision.EspProvisioningRequest
import com.espressif.iot.esptouch2.provision.EspProvisioningResult
import expo.modules.kotlin.exception.CodedException
import expo.modules.kotlin.exception.Exceptions
import expo.modules.kotlin.modules.Module
import expo.modules.kotlin.modules.ModuleDefinition
import java.net.Inet4Address
import java.util.ArrayDeque

// Native helpers for the pairing flow (see the iOS module for the overview):
// ESPTouch V2 with Espressif's library, mDNS browsing with TXT records (NsdManager),
// and releasing the process network binding left by AP-mode provisioning.
class SmarthomeNativeModule : Module() {
  private val context: Context
    get() = appContext.reactContext ?: throw Exceptions.ReactContextLost()

  private var provisioner: EspProvisioner? = null
  private var multicastLock: WifiManager.MulticastLock? = null
  private var discovery: NsdManager.DiscoveryListener? = null
  private val resolveQueue = ArrayDeque<NsdServiceInfo>()
  private var resolving = false
  private val main = Handler(Looper.getMainLooper())

  override fun definition() = ModuleDefinition {
    Name("SmarthomeNative")

    Events("onEsptouchResult", "onEsptouchStopped", "onEsptouchError", "onServiceFound", "onServiceLost")

    OnDestroy {
      stopEsptouch()
      stopMdns()
    }

    AsyncFunction("esptouchStart") { ssid: String, bssid: String, password: String, aesKey: String, reservedDataHex: String ->
      val ssidBytes = ssid.toByteArray(Charsets.UTF_8)
      val passwordBytes = password.toByteArray(Charsets.UTF_8)
      val keyBytes = aesKey.toByteArray(Charsets.UTF_8)
      val reserved = hexToBytes(reservedDataHex) ?: throw InvalidArgumentException("reservedDataHex must be hex")
      if (ssidBytes.isEmpty() || ssidBytes.size > 32) throw InvalidArgumentException("ssid must be 1 to 32 bytes")
      if (passwordBytes.size > 64) throw InvalidArgumentException("password must be at most 64 bytes")
      if (keyBytes.size != 16) throw InvalidArgumentException("aesKey must be 16 bytes")
      if (reserved.size > 64) throw InvalidArgumentException("reserved data must be at most 64 bytes")

      stopEsptouch()
      val request = EspProvisioningRequest.Builder(context)
        .setSSID(ssidBytes)
        .setBSSID(macToBytes(bssid) ?: ByteArray(6))
        .setPassword(passwordBytes)
        .setReservedData(reserved)
        .setAESKey(keyBytes)
        .build()

      val wifi = context.applicationContext.getSystemService(Context.WIFI_SERVICE) as WifiManager
      multicastLock = wifi.createMulticastLock("smarthome-esptouch").apply {
        setReferenceCounted(false)
        acquire()
      }
      val p = EspProvisioner(context.applicationContext)
      provisioner = p
      p.startProvisioning(request, object : EspProvisioningListener {
        override fun onStart() {}

        override fun onResponse(result: EspProvisioningResult) {
          sendEvent("onEsptouchResult", mapOf("address" to (result.address?.hostAddress ?: ""), "bssid" to result.bssid))
        }

        override fun onStop() {
          releaseMulticast()
          sendEvent("onEsptouchStopped", mapOf<String, Any>())
        }

        override fun onError(e: Exception) {
          sendEvent("onEsptouchError", mapOf("message" to (e.message ?: e.javaClass.simpleName)))
        }
      })
    }

    Function("esptouchStop") { stopEsptouch() }

    Function("mdnsStart") { type: String -> startMdns(type) }

    Function("mdnsStop") { stopMdns() }

    // The ESP provisioning library joins the device network itself on Android.
    AsyncFunction("joinHotspot") { _: String, _: String -> "unsupported" }

    Function("forgetHotspot") { _: String -> }

    // AP-mode provisioning binds the app to the device network; give it back to
    // the system default (the home Wi-Fi) once the device access point closes.
    Function("releaseNetworkBinding") {
      val cm = context.getSystemService(Context.CONNECTIVITY_SERVICE) as ConnectivityManager
      cm.bindProcessToNetwork(null)
    }
  }

  private fun stopEsptouch() {
    provisioner?.let {
      try {
        it.stopProvisioning()
        it.close()
      } catch (_: Exception) {
      }
    }
    provisioner = null
    releaseMulticast()
  }

  private fun releaseMulticast() {
    multicastLock?.let { if (it.isHeld) it.release() }
    multicastLock = null
  }

  private fun nsd(): NsdManager = context.getSystemService(Context.NSD_SERVICE) as NsdManager

  private fun startMdns(rawType: String) {
    stopMdns()
    // NsdManager wants "_smarthome._tcp" without the trailing ".local."
    val type = rawType.removeSuffix(".").removeSuffix("local").removeSuffix(".")
    val listener = object : NsdManager.DiscoveryListener {
      override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {}
      override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {}
      override fun onDiscoveryStarted(serviceType: String) {}
      override fun onDiscoveryStopped(serviceType: String) {}
      override fun onServiceFound(info: NsdServiceInfo) {
        main.post {
          resolveQueue.add(info)
          resolveNext()
        }
      }
      override fun onServiceLost(info: NsdServiceInfo) {
        sendEvent("onServiceLost", mapOf("name" to info.serviceName))
      }
    }
    discovery = listener
    nsd().discoverServices(type, NsdManager.PROTOCOL_DNS_SD, listener)
  }

  // NsdManager resolves one service at a time.
  @Suppress("DEPRECATION")
  private fun resolveNext() {
    if (resolving) return
    val next = resolveQueue.poll() ?: return
    resolving = true
    nsd().resolveService(next, object : NsdManager.ResolveListener {
      override fun onResolveFailed(info: NsdServiceInfo, errorCode: Int) {
        main.post {
          resolving = false
          resolveNext()
        }
      }

      override fun onServiceResolved(info: NsdServiceInfo) {
        val txt = info.attributes.mapValues { (_, v) -> v?.toString(Charsets.UTF_8) ?: "" }
        val host = info.host
        val addresses = if (host is Inet4Address) listOf(host.hostAddress ?: "") else listOf()
        sendEvent(
          "onServiceFound",
          mapOf(
            "name" to info.serviceName,
            "host" to (host?.hostName ?: ""),
            "port" to info.port,
            "addresses" to addresses,
            "txt" to txt
          )
        )
        main.post {
          resolving = false
          resolveNext()
        }
      }
    })
  }

  private fun stopMdns() {
    discovery?.let {
      try {
        nsd().stopServiceDiscovery(it)
      } catch (_: Exception) {
      }
    }
    discovery = null
    resolveQueue.clear()
    resolving = false
  }

  private fun hexToBytes(hex: String): ByteArray? {
    if (hex.length % 2 != 0) return null
    return try {
      ByteArray(hex.length / 2) { i -> hex.substring(i * 2, i * 2 + 2).toInt(16).toByte() }
    } catch (_: NumberFormatException) {
      null
    }
  }

  private fun macToBytes(mac: String): ByteArray? {
    val parts = mac.split(":")
    if (parts.size != 6) return null
    return try {
      ByteArray(6) { i -> parts[i].toInt(16).toByte() }
    } catch (_: NumberFormatException) {
      null
    }
  }
}

class InvalidArgumentException(message: String) : CodedException("E_INVALID_ARGUMENT", message, null)
