# HTTP listeners and SSDP-only devices

`UpnpInit2(interface, port)` preserves the traditional SDK startup: when the
internal webserver is compiled in, initialization opens HTTP TCP listeners before
any device or client is registered. Depending on the build and interface, these
serve IPv4, IPv6 link-local and IPv6 unique/global addresses. The listeners are
shared by HTTP content serving, SOAP control and GENA eventing.

`UpnpInit3(interface, port, UPNP_INIT_DEFAULT)` has the same behavior.
`UpnpInit3(interface, port, UPNP_INIT_NO_WEB_SERVER)` initializes the SDK without
opening any of those TCP listeners. SSDP discovery and advertisements still use
UDP sockets, including the SDK's local control socket. Outgoing HTTP requests,
such as fetching a device description from another webserver, remain available.
This option does not make the process socket-free.

## Announce a BasicDevice using an existing webserver

A BasicDevice without services needs neither SOAP control nor GENA eventing.
Its description can be served by an application's existing HTTP server. There
is no reason to expose another HTTP listener solely to announce that device.

Publish a description such as the following on the existing server:

```xml
<?xml version="1.0"?>
<root xmlns="urn:schemas-upnp-org:device-1-0">
  <specVersion><major>1</major><minor>0</minor></specVersion>
  <device>
    <deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType>
    <friendlyName>Example BasicDevice</friendlyName>
    <manufacturer>Example</manufacturer>
    <modelName>BasicDevice</modelName>
    <UDN>uuid:9b46b0a8-98e6-40aa-a12a-5a0b1baacafd</UDN>
  </device>
</root>
```

Choose a stable, unique UDN for the actual device. The URL passed to registration
must be reachable both by the SDK (which downloads the XML) and by discovering
control points. The following sequence illustrates an IPv4 device; `callback`
is the application's `Upnp_FunPtr` callback, which is required even for a device
without services:

```c
UpnpDevice_Handle device;
int ret = UpnpInit3("eth0", 0, UPNP_INIT_NO_WEB_SERVER);
if (ret != UPNP_E_SUCCESS)
    return ret;

ret = UpnpRegisterRootDevice3(
    "http://192.0.2.10:8080/device.xml", callback, NULL, &device, AF_INET);
if (ret == UPNP_E_SUCCESS) {
    ret = UpnpSendAdvertisement(device, 1800);
    if (ret == UPNP_E_SUCCESS) {
        /* Run the application until it is time to shut down. */
    }
    UpnpUnRegisterRootDevice(device);
}
UpnpFinish();
return ret;
```

The advertised SSDP `LOCATION` remains the supplied external URL. Registration,
advertisements, client registration and server-port queries never implicitly
activate the internal HTTP listeners. Registration modes that require the SDK
to host an XML alias (including local file/buffer descriptions) instead fail with
`UPNP_E_NO_WEB_SERVER` when initialized with `UPNP_INIT_NO_WEB_SERVER`.

## SDK lifetime and compatibility

`UPNP_INIT_NO_WEB_SERVER` applies until `UpnpFinish()`. The SDK does not create
HTTP listeners at any point in that lifetime, and the preferred port is ignored.
`UpnpGetServerPort()`, `UpnpGetServerPort6()` and `UpnpGetServerUlaGuaPort6()`
return `0`. `UpnpEnableWebserver(1)` and `UpnpEnableWebserver(0)` return
`UPNP_E_NO_WEB_SERVER`; neither changes this mode. Configuring the internal
webserver root directory or CORS string also returns `UPNP_E_NO_WEB_SERVER`. To use the SDK HTTP listeners,
finish the SDK and initialize again with the default flags.

New synchronous and asynchronous GENA subscriptions return
`UPNP_E_NO_WEB_SERVER`, because the SDK cannot receive event notifications.
An asynchronous subscription rejected this way queues no work and invokes no
completion callback. Devices requiring SDK SOAP or GENA endpoints must use normal
initialization instead.

With `UpnpInit2()` or `UpnpInit3(..., UPNP_INIT_DEFAULT)`,
`UpnpEnableWebserver()` retains its existing behavior: it toggles HTTP content
serving, while the HTTP listeners, SOAP control and GENA eventing remain active.
`UpnpIsWebserverEnabled()` reports content serving, not listener availability.
Disabling content serving therefore does not prevent GENA subscriptions.

When internal webserver support is compiled out, initialization never opens HTTP
listeners and `UpnpEnableWebserver()` returns `UPNP_E_NO_WEB_SERVER`.
