// Native configuration the app needs for device setup and local control.
// Applied by `expo prebuild` (never edit ios/ or android/ by hand).
//
// iOS
//   Entitlements
//     com.apple.developer.networking.HotspotConfiguration  join the device AP (NEHotspotConfiguration)
//     com.apple.developer.networking.wifi-info             read the current Wi-Fi name
//     com.apple.developer.networking.multicast             ESPTouch V2 broadcast; ONLY when the
//                                                          `multicast` option is true, because Apple
//                                                          must approve it for the team first
//     With `personalTeam: true` the first two are left out: Apple's free (personal)
//     teams cannot sign them. The app then asks the user to join the device AP in
//     Settings and to type the Wi-Fi name. Remove the option on a paid team.
//   Info.plist
//     NSLocalNetworkUsageDescription, NSBonjourServices    local network + mDNS discovery
//     NSAppTransportSecurity.NSAllowsLocalNetworking       plain HTTP/WebSocket to the device on the LAN
//                                                          (messages are authenticated with HMAC)
// Android
//   permissions for Wi-Fi state, multicast (ESPTouch, mDNS) and nearby Wi-Fi devices;
//   location comes from expo-location.
const { AndroidConfig, createRunOncePlugin, withEntitlementsPlist, withInfoPlist } = require('expo/config-plugins');

const pkg = { name: 'with-smarthome', version: '1.0.0' };

const DEFAULTS = {
  multicast: false,
  personalTeam: false,
  localNetworkPermission: 'Allow $(PRODUCT_NAME) to find and control your shutter controllers on your home network.',
  bonjourServices: ['_smarthome._tcp', '_http._tcp'],
};

function withSmarthome(config, props = {}) {
  const opts = { ...DEFAULTS, ...props };

  config = withEntitlementsPlist(config, (c) => {
    for (const key of ['com.apple.developer.networking.HotspotConfiguration', 'com.apple.developer.networking.wifi-info']) {
      if (opts.personalTeam) delete c.modResults[key];
      else c.modResults[key] = true;
    }
    if (opts.multicast) c.modResults['com.apple.developer.networking.multicast'] = true;
    else delete c.modResults['com.apple.developer.networking.multicast'];
    return c;
  });

  config = withInfoPlist(config, (c) => {
    const p = c.modResults;
    p.NSLocalNetworkUsageDescription = opts.localNetworkPermission;
    p.NSBonjourServices = Array.from(new Set([...(p.NSBonjourServices || []), ...opts.bonjourServices]));
    // No arbitrary loads: the device is reached by IP address or .local name, which ATS
    // exempts through NSAllowsLocalNetworking; everything else must use HTTPS.
    p.NSAppTransportSecurity = { ...(p.NSAppTransportSecurity || {}), NSAllowsArbitraryLoads: false, NSAllowsLocalNetworking: true };
    // The ESP provisioning SDK links CoreBluetooth for its BLE transport, which this app
    // does not use; App Store processing still requires the key to be present.
    p.NSBluetoothAlwaysUsageDescription =
      p.NSBluetoothAlwaysUsageDescription || 'This app sets up devices over Wi-Fi and does not use Bluetooth.';
    return c;
  });

  config = AndroidConfig.Permissions.withPermissions(config, [
    'android.permission.INTERNET',
    'android.permission.ACCESS_NETWORK_STATE',
    'android.permission.CHANGE_NETWORK_STATE',
    'android.permission.ACCESS_WIFI_STATE',
    'android.permission.CHANGE_WIFI_STATE',
    'android.permission.CHANGE_WIFI_MULTICAST_STATE',
    'android.permission.NEARBY_WIFI_DEVICES',
  ]);

  return config;
}

module.exports = createRunOncePlugin(withSmarthome, pkg.name, pkg.version);
