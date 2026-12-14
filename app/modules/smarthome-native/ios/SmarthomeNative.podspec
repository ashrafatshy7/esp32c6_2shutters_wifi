Pod::Spec.new do |s|
  s.name           = 'SmarthomeNative'
  s.version        = '1.0.0'
  s.summary        = 'ESPTouch V2 (EZ mode), mDNS discovery and Wi-Fi hotspot helpers for the Smart Home app'
  s.description    = s.summary
  s.license        = { :type => 'MIT / ESPRESSIF MIT (vendor/ESPTouchV2)' }
  s.author         = 'Smart Home'
  s.homepage       = 'https://github.com/EspressifApp/EsptouchForIOS'
  s.platforms      = { :ios => '16.4' }
  s.swift_version  = '5.9'
  s.source         = { git: '' }
  s.static_framework = true

  s.dependency 'ExpoModulesCore'

  # Swift module + Espressif's official ESPTouch V2 sources (unmodified, see vendor/ESPTouchV2/SOURCE.txt).
  s.source_files = '*.swift', 'vendor/ESPTouchV2/*.{h,m}'
  s.public_header_files = 'vendor/ESPTouchV2/ESPProvisioner.h', 'vendor/ESPTouchV2/ESPProvisioningRequest.h',
                          'vendor/ESPTouchV2/ESPProvisioningResult.h', 'vendor/ESPTouchV2/ESPProvisioningUDP.h',
                          'vendor/ESPTouchV2/ESPProvisioningListeners.h', 'vendor/ESPTouchV2/GCDAsyncUdpSocket.h'
  s.frameworks = 'NetworkExtension', 'SystemConfiguration', 'CFNetwork'
  s.pod_target_xcconfig = {
    'DEFINES_MODULE' => 'YES',
    'SWIFT_COMPILATION_MODE' => 'wholemodule',
    'GCC_WARN_INHIBIT_ALL_WARNINGS' => 'YES'
  }
end
