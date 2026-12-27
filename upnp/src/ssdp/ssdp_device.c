/**************************************************************************
 *
 * Copyright (c) 2000-2003 Intel Corporation
 * All rights reserved.
 * Copyright (C) 2011-2012 France Telecom All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the following disclaimer.
 * - Redistributions in binary form must reproduce the above copyright notice,
 * this list of conditions and the following disclaimer in the documentation
 * and/or other materials provided with the distribution.
 * - Neither name of Intel Corporation nor the names of its contributors
 * may be used to endorse or promote products derived from this software
 * without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL INTEL OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 **************************************************************************/

/*!
 * \addtogroup SSDPlib
 *
 * @{
 *
 * \file
 */

#include "TimerThread.h"
#include "config.h"
#include "membuffer.h"
#include "upnp.h"
#include "upnpdebug.h"
#include "upnpdebug_internal.h"
#include "upnputil.h"
#include <errno.h>
#include <stdlib.h>
#include <sys/types.h>

#ifdef INCLUDE_DEVICE_APIS
	#if EXCLUDE_SSDP == 0

		#include "ThreadPool.h"
		#include "UpnpInet.h"
		#include "httpparser.h"
		#include "httpreadwrite.h"
		#include "ssdplib.h"
		#include "statcodes.h"
		#include "upnpapi.h"

		#include <assert.h>
		#include <stdio.h>
		#include <string.h>

		#include "posix_overwrites.h" // IWYU pragma: keep

		#define MSGTYPE_SHUTDOWN 0
		#define MSGTYPE_ADVERTISEMENT 1
		#define MSGTYPE_REPLY 2

void advertiseAndReplyThread(void *data)
{
	SsdpSearchReply *arg = (SsdpSearchReply *)data;

	AdvertiseAndReply(0,
		arg->handle,
		arg->event.RequestType,
		(struct sockaddr *)&arg->dest_addr,
		arg->event.DeviceType,
		arg->event.UDN,
		arg->event.ServiceType,
		arg->MaxAge);
	free(arg);
}

		#ifdef INCLUDE_DEVICE_APIS
int ssdp_is_local_source(const struct sockaddr_storage *source)
{
	const struct in6_addr *src6;
	struct in_addr src4;
	struct in_addr own4;
	struct in_addr netmask;
	struct in6_addr own6;
	uint32_t a;
	unsigned bits;
	unsigned i;

	switch (source->ss_family) {
	case AF_INET:
		src4 = ((const struct sockaddr_in *)source)->sin_addr;
		a = ntohl(src4.s_addr);
		/* 127.0.0.0/8 and 169.254.0.0/16 */
		if ((a & 0xFF000000u) == 0x7F000000u ||
			(a & 0xFFFF0000u) == 0xA9FE0000u)
			return 1;
		if (inet_pton(AF_INET, gIF_IPV4, &own4) != 1 ||
			inet_pton(AF_INET, gIF_IPV4_NETMASK, &netmask) != 1)
			return 0;
		if (is_rfc1918_addr(own4) && is_rfc1918_addr(src4))
			return 1;
		return (src4.s_addr & netmask.s_addr) ==
		       (own4.s_addr & netmask.s_addr);
	case AF_INET6:
		src6 = &((const struct sockaddr_in6 *)source)->sin6_addr;
		/* fc00::/7 are the unique local addresses */
		if (IN6_IS_ADDR_LOOPBACK(src6) || IN6_IS_ADDR_LINKLOCAL(src6) ||
			(src6->s6_addr[0] & 0xFEu) == 0xFCu)
			return 1;
		/* A length of 0 means that the prefix is not known. */
		bits = gIF_IPV6_ULA_GUA_PREFIX_LENGTH;
		if (bits == 0 || bits > 128 ||
			inet_pton(AF_INET6, gIF_IPV6_ULA_GUA, &own6) != 1)
			return 0;
		for (i = 0; i < bits; i++) {
			if ((src6->s6_addr[i / 8] ^ own6.s6_addr[i / 8]) &
				(0x80u >> (i % 8)))
				return 0;
		}
		return 1;
	default:
		return 0;
	}
}

void ssdp_handle_device_request(
	http_message_t *hmsg, struct sockaddr_storage *dest_addr)
{
			#define MX_FUDGE_FACTOR 10
			/* UDA 1.1: a device treats MX values above 5 as 5. */
			#define MX_MAX 5
	int handle, start;
	struct Handle_Info *dev_info = NULL;
	memptr hdr_value;
	int mx;
	char save_char;
	SsdpEvent event;
	int ret_code;
	SsdpSearchReply *threadArg = NULL;
	ThreadPoolJob job;
	int replyTime;
	int maxAge;

	memset(&job, 0, sizeof(job));

	if (!ssdp_is_local_source(dest_addr))
		return;
	/* check man hdr. */
	if (httpmsg_find_hdr(hmsg, HDR_MAN, &hdr_value) == NULL ||
		memptr_cmp(&hdr_value, "\"ssdp:discover\"") != 0)
		/* bad or missing hdr. */
		return;
	/* MX header. */
	if (httpmsg_find_hdr(hmsg, HDR_MX, &hdr_value) == NULL ||
		(mx = raw_to_int(&hdr_value, 10)) < 0)
		return;
	/* ST header. */
	if (httpmsg_find_hdr(hmsg, HDR_ST, &hdr_value) == NULL)
		return;
	save_char = hdr_value.buf[hdr_value.length];
	hdr_value.buf[hdr_value.length] = '\0';
	ret_code = ssdp_request_type(hdr_value.buf, &event);
	/* restore. */
	hdr_value.buf[hdr_value.length] = save_char;
	if (ret_code == -1)
		/* bad ST header. */
		return;
	/* The reply window, the same for every device below. Cap the mx: a
	 * huge value would keep the reply job queued (memory pinned) for an
	 * unbounded time. */
	if (mx > MX_MAX)
		mx = MX_MAX;
	/* Subtract a percentage from the mx to allow for network and
	 * processing delays (i.e. if search is for 30 seconds, respond
	 * within 0 - 27 seconds). */
	if (mx >= 2)
		mx -= MAXVAL(1, mx / MX_FUDGE_FACTOR);
	if (mx < 1)
		mx = 1;

	start = 0;
	for (;;) {
		HandleLock(__FILE__, __LINE__);
		/* device info. */
		switch (GetDeviceHandleInfo(
			start, (int)dest_addr->ss_family, &handle, &dev_info)) {
		case HND_DEVICE:
			break;
		default:
			HandleUnlock(__FILE__, __LINE__);
			/* no info found. */
			return;
		}
		maxAge = dev_info->MaxAge;
		HandleUnlock(__FILE__, __LINE__);

		UpnpPrintf(UPNP_INFO,
			API,
			__FILE__,
			__LINE__,
			"MAX-AGE     =  %d\n",
			maxAge);
		UpnpPrintf(UPNP_INFO,
			API,
			__FILE__,
			__LINE__,
			"MX          =  %d\n",
			event.Mx);
		UpnpPrintf(UPNP_INFO,
			API,
			__FILE__,
			__LINE__,
			"DeviceType   =  %s\n",
			event.DeviceType);
		UpnpPrintf(UPNP_INFO,
			API,
			__FILE__,
			__LINE__,
			"DeviceUuid   =  %s\n",
			event.UDN);
		UpnpPrintf(UPNP_INFO,
			API,
			__FILE__,
			__LINE__,
			"ServiceType =  %s\n",
			event.ServiceType);
		threadArg = (SsdpSearchReply *)malloc(sizeof(SsdpSearchReply));
		if (threadArg == NULL)
			return;
		threadArg->handle = handle;
		memcpy(&threadArg->dest_addr,
			dest_addr,
			sizeof(threadArg->dest_addr));
		threadArg->event = event;
		threadArg->MaxAge = maxAge;

		TPJobInit(&job, advertiseAndReplyThread, threadArg);
		TPJobSetFreeFunction(&job, (free_routine)free);

		replyTime = rand() % mx;
		if (TimerThreadSchedule(&gTimerThread,
			    replyTime,
			    REL_SEC,
			    &job,
			    SHORT_TERM,
			    NULL) != 0)
			free(threadArg);
		start = handle;
	}
}
		#endif

static void ProcessSocketError(
	const char *file, int line, const char *function_name)
{
	char errorBuffer[ERROR_BUFFER_LEN];

	strerror_r(errno, errorBuffer, ERROR_BUFFER_LEN);
	UpnpPrintf(UPNP_INFO,
		SSDP,
		file,
		line,
		"SSDP_LIB: New Request Handler:"
		"Error in %s(): %s\n",
		function_name,
		errorBuffer);
}

		#define PROCESS_SOCKET_ERROR(file, line, rc, error, func_name) \
			do { \
				if (rc == -1) { \
					ProcessSocketError( \
						file, line, func_name); \
					ret = error; \
					goto end_SendToCaller; \
				} \
			} while (0)

/*!
 * \brief Handles the request for one potential target port
 *
 * \return UPNP_E_SUCCESS if successful else appropriate error.
 */
static int SendToCaller(
	/*! [in] Address detail for socket */
	struct addrinfo *res,
	/*! [in] Socket address, to send the reply. */
	struct sockaddr *DestAddr,
	/*! [in] Number of packet to be sent. */
	int NumPacket,
	/*! [in] Request content */
	char **RqPacket,
	/*! [in] Ip address, to send the reply. */
	struct in_addr *replyAddr)
{
	int rc;
	SOCKET ReplySock;
	socklen_t socklen = sizeof(struct sockaddr_storage);
	int Index;
	static const int yes = 1;
	/* a/c to UPNP Spec */
	static const int ttl = 4;
		#ifdef UPNP_ENABLE_IPV6
	static const int hops = 1;
		#endif
	char buf_ntop[INET6_ADDRSTRLEN];
	int ret = UPNP_E_SUCCESS;
	int bindrc = 0;

	ReplySock = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
	if (ReplySock == INVALID_SOCKET) {
		ProcessSocketError(__FILE__, __LINE__, "socket");
		ret = UPNP_E_OUTOF_SOCKET;
		goto end_SendToCallerDontClose;
	}
	rc = setsockopt(ReplySock,
		SOL_SOCKET,
		SO_REUSEADDR,
		(OPTION_VALUE_CAST)&yes,
		sizeof(yes));
	PROCESS_SOCKET_ERROR(
		__FILE__, __LINE__, rc, UPNP_E_SOCKET_ERROR, "setsockopt-1");
		#if (defined(BSD) && !defined(__GNU__)) || \
			defined(__APPLE__) || \
			(defined(__linux__) && defined(SO_REUSEPORT))
	rc = setsockopt(ReplySock,
		SOL_SOCKET,
		SO_REUSEPORT,
		(OPTION_VALUE_CAST)&yes,
		sizeof(yes));
	PROCESS_SOCKET_ERROR(
		__FILE__, __LINE__, rc, UPNP_E_SOCKET_ERROR, "setsockopt-1x");
		#endif /* (BSD && !__GNU__) || __APPLE__ || (__linux__ && \
			  SO_REUSEPORT) */
	bindrc = bind(ReplySock, res->ai_addr, res->ai_addrlen);
	PROCESS_SOCKET_ERROR(
		__FILE__, __LINE__, bindrc, UPNP_E_SOCKET_BIND, "bind");

	switch (DestAddr->sa_family) {
	case AF_INET:
		inet_ntop(AF_INET,
			&((struct sockaddr_in *)DestAddr)->sin_addr,
			buf_ntop,
			sizeof(buf_ntop));
		rc = setsockopt(ReplySock,
			IPPROTO_IP,
			IP_MULTICAST_IF,
			(OPTION_VALUE_CAST)replyAddr,
			sizeof(*replyAddr));
		PROCESS_SOCKET_ERROR(__FILE__,
			__LINE__,
			rc,
			UPNP_E_SOCKET_ERROR,
			"setsockopt-2");
		rc = setsockopt(ReplySock,
			IPPROTO_IP,
			IP_MULTICAST_TTL,
			(OPTION_VALUE_CAST)&ttl,
			sizeof(ttl));
		PROCESS_SOCKET_ERROR(__FILE__,
			__LINE__,
			rc,
			UPNP_E_SOCKET_ERROR,
			"setsockopt-3");
		socklen = sizeof(struct sockaddr_in);
		break;
		#ifdef UPNP_ENABLE_IPV6
	case AF_INET6:
		inet_ntop(AF_INET6,
			&((struct sockaddr_in6 *)DestAddr)->sin6_addr,
			buf_ntop,
			sizeof(buf_ntop));
		rc = setsockopt(ReplySock,
			IPPROTO_IPV6,
			IPV6_MULTICAST_IF,
			(OPTION_VALUE_CAST)&gIF_INDEX,
			sizeof(gIF_INDEX));
		PROCESS_SOCKET_ERROR(__FILE__,
			__LINE__,
			rc,
			UPNP_E_SOCKET_ERROR,
			"setsockopt-2");
		rc = setsockopt(ReplySock,
			IPPROTO_IPV6,
			IPV6_MULTICAST_HOPS,
			(OPTION_VALUE_CAST)&hops,
			sizeof(hops));
		PROCESS_SOCKET_ERROR(__FILE__,
			__LINE__,
			rc,
			UPNP_E_SOCKET_ERROR,
			"setsockopt-3");
		break;
		#endif
	}

	for (Index = 0; Index < NumPacket; Index++) {
		ssize_t sendrc;
		UpnpPrintf(UPNP_INFO,
			SSDP,
			__FILE__,
			__LINE__,
			">>> SSDP SEND to %s >>>\n%s\n",
			buf_ntop,
			*(RqPacket + Index));
		sendrc = sendto(ReplySock,
			*(RqPacket + Index),
			strlen(*(RqPacket + Index)),
			0,
			DestAddr,
			socklen);
		PROCESS_SOCKET_ERROR(__FILE__,
			__LINE__,
			sendrc,
			UPNP_E_SOCKET_WRITE,
			"sendto");
	}

end_SendToCaller:
	UpnpCloseSocket(ReplySock);

end_SendToCallerDontClose:

	return ret;
}

/*!
 * \brief Works as a request handler which passes the HTTP request string
 * to multicast channel.
 *
 * \return UPNP_E_SUCCESS if successful else appropriate error.
 */
static int NewRequestHandler(
	/*! [in] Ip address, to send the reply. */
	struct sockaddr *DestAddr,
	/*! [in] Number of packet to be sent. */
	int NumPacket,
	/*! [in] Request content */
	char **RqPacket)
{
	int rc;
	struct in_addr replyAddr;
	struct addrinfo hints, *result, *res;
	int ret = UPNP_E_SOCKET_ERROR;

	if (strlen(gIF_IPV4) > (size_t)0 &&
		!inet_pton(AF_INET, gIF_IPV4, &replyAddr)) {
		return UPNP_E_INVALID_PARAM;
	}
	/* With no IPv4 address there is nothing to send IPv4 messages from,
	 * and replyAddr is not set. */
	if (DestAddr->sa_family == AF_INET && strlen(gIF_IPV4) == (size_t)0)
		return UPNP_E_INVALID_PARAM;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = DestAddr->sa_family;
	hints.ai_socktype = SOCK_DGRAM;
	hints.ai_flags = AI_PASSIVE;
	hints.ai_protocol = 0;
	hints.ai_canonname = NULL;
	hints.ai_addr = NULL;
	hints.ai_next = NULL;

		#ifdef UPNP_ENABLE_IPV6
	if (DestAddr->sa_family != AF_INET6 && DestAddr->sa_family != AF_INET)
		#else
	if (DestAddr->sa_family != AF_INET)
		#endif
	{
		UpnpPrintf(UPNP_CRITICAL,
			SSDP,
			__FILE__,
			__LINE__,
			"Invalid destination address specified.");
		ret = UPNP_E_NETWORK_ERROR;
		goto end_NewRequestHandler;
	}

	// getaddrinfo() returns a list of address structures.
	// Try each address until we successfully bind(2).
	// If socket(2) (or bind(2)) fails, we (close the socket
	// and) try the next address
	if ((rc = getaddrinfo(NULL, SSDP_PORT_STR, &hints, &result)) != 0) {
		UpnpPrintf(UPNP_INFO,
			SSDP,
			__FILE__,
			__LINE__,
			"SSDP_LIB: New Request Handler:"
			"Error in getaddrinfo(): %s\n",
			gai_strerror(rc));
		ret = UPNP_E_SOCKET_ERROR;
		goto end_NewRequestHandler;
	}

	for (res = result; res != NULL; res = res->ai_next) {
		if (SendToCaller(
			    res, DestAddr, NumPacket, RqPacket, &replyAddr) ==
			UPNP_E_SUCCESS)
			ret = UPNP_E_SUCCESS; // one successful send makes
					      // response successful
	}
	freeaddrinfo(result);

end_NewRequestHandler:

	return ret;
}

/*!
 * \brief
 *
 * \return 1 if an inet6 @ has been found.
 */
static int extractIPv6address(char *url, char *address)
{
	int i = 0;
	int j = 0;
	int ret = 0;

	while (url[i] != '[' && url[i] != '\0') {
		i++;
	}
	if (url[i] == '\0') {
		goto exit_function;
	}

	/* bracket has been found, we deal with an IPv6 address */
	i++;
	while (url[i] != '\0' && url[i] != ']') {
		address[j] = url[i];
		i++;
		j++;
	}
	if (url[i] == '\0') {
		goto exit_function;
	}

	if (url[i] == ']') {
		address[j] = '\0';
		ret = 1;
	}

exit_function:
	return ret;
}

/*!
 * \brief
 *
 * \return 1 if the Url contains an ULA or GUA IPv6 address, 0 otherwise.
 */
static int isUrlV6UlaGua(char *descdocUrl)
{
	char address[INET6_ADDRSTRLEN];
	struct in6_addr v6_addr;

	if (extractIPv6address(descdocUrl, address)) {
		inet_pton(AF_INET6, address, &v6_addr);
		return !IN6_IS_ADDR_LINKLOCAL(&v6_addr);
	}

	return 0;
}

/*!
 * \brief Creates a HTTP request packet. Depending on the input parameter,
 * it either creates a service advertisement request or service shutdown
 * request etc.
 */
static void CreateServicePacket(
	/*! [in] type of the message (Search Reply, Advertisement
	 * or Shutdown). */
	int msg_type,
	/*! [in] ssdp type. */
	const char *nt,
	/*! [in] unique service name ( go in the HTTP Header). */
	char *usn,
	/*! [in] Location URL. */
	char *location,
	/*! [in] Service duration in sec. */
	int duration,
	/*! [out] Output buffer filled with HTTP statement. */
	char **packet,
	/*! [in] Address family of the HTTP request. */
	int AddressFamily,
	/*! [in] PowerState as defined by UPnP Low Power. */
	int PowerState,
	/*! [in] SleepPeriod as defined by UPnP Low Power. */
	int SleepPeriod,
	/*! [in] RegistrationState as defined by UPnP Low Power. */
	int RegistrationState)
{
	int ret_code;
	const char *nts;
	membuffer buf;

	/* Notf == 0 means service shutdown,
	 * Notf == 1 means service advertisement,
	 * Notf == 2 means reply */
	membuffer_init(&buf);
	buf.size_inc = (size_t)30;
	*packet = NULL;
	if (msg_type == MSGTYPE_REPLY) {
		if (PowerState > 0) {
		#ifdef UPNP_HAVE_OPTSSDP
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"R"
				"sdc"
				"D"
				"sc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"Xc"
				"ssc"
				"ssc"
				"sdc"
				"sdc"
				"sdcc",
				HTTP_OK,
				"CACHE-CONTROL: max-age=",
				duration,
				"EXT:",
				"LOCATION: ",
				location,
				"OPT: ",
				"\"http://schemas.upnp.org/upnp/1/0/\"; ns=01",
				"01-NLS: ",
				gUpnpSdkNLSuuid,
				X_USER_AGENT,
				"ST: ",
				nt,
				"USN: ",
				usn,
				"Powerstate: ",
				PowerState,
				"SleepPeriod: ",
				SleepPeriod,
				"RegistrationState: ",
				RegistrationState);
		#else
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"R"
				"sdc"
				"D"
				"sc"
				"ssc"
				"S"
				"ssc"
				"ssc"
				"sdc"
				"sdc"
				"sdcc",
				HTTP_OK,
				"CACHE-CONTROL: max-age=",
				duration,
				"EXT:",
				"LOCATION: ",
				location,
				"ST: ",
				nt,
				"USN: ",
				usn,
				"Powerstate: ",
				PowerState,
				"SleepPeriod: ",
				SleepPeriod,
				"RegistrationState: ",
				RegistrationState);
		#endif /* UPNP_HAVE_OPTSSDP */
		} else {
		#ifdef UPNP_HAVE_OPTSSDP
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"R"
				"sdc"
				"D"
				"sc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"Xc"
				"ssc"
				"sscc",
				HTTP_OK,
				"CACHE-CONTROL: max-age=",
				duration,
				"EXT:",
				"LOCATION: ",
				location,
				"OPT: ",
				"\"http://schemas.upnp.org/upnp/1/0/\"; ns=01",
				"01-NLS: ",
				gUpnpSdkNLSuuid,
				X_USER_AGENT,
				"ST: ",
				nt,
				"USN: ",
				usn);
		#else
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"R"
				"sdc"
				"D"
				"sc"
				"ssc"
				"S"
				"ssc"
				"sscc",
				HTTP_OK,
				"CACHE-CONTROL: max-age=",
				duration,
				"EXT:",
				"LOCATION: ",
				location,
				"ST: ",
				nt,
				"USN: ",
				usn);
		#endif /* UPNP_HAVE_OPTSSDP */
		}
		if (ret_code != 0) {
			return;
		}
	} else if (msg_type == MSGTYPE_ADVERTISEMENT ||
		   msg_type == MSGTYPE_SHUTDOWN) {
		const char *host = NULL;

		if (msg_type == MSGTYPE_ADVERTISEMENT)
			nts = "ssdp:alive";
		else
			/* shutdown */
			nts = "ssdp:byebye";
		/* NOTE: The CACHE-CONTROL and LOCATION headers are not present
		 * in
		 * a shutdown msg, but are present here for MS WinMe interop. */
		switch (AddressFamily) {
		case AF_INET:
			host = SSDP_IP;
			break;
		default:
			if (isUrlV6UlaGua(location))
				host = "[" SSDP_IPV6_SITELOCAL "]";
			else
				host = "[" SSDP_IPV6_LINKLOCAL "]";
		}
		if (PowerState > 0) {
		#ifdef UPNP_HAVE_OPTSSDP
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"Q"
				"sssdc"
				"sdc"
				"ssc"
				"ssc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"Xc"
				"ssc"
				"sdc"
				"sdc"
				"sdcc",
				HTTPMETHOD_NOTIFY,
				"*",
				(size_t)1,
				"HOST: ",
				host,
				":",
				SSDP_PORT,
				"CACHE-CONTROL: max-age=",
				duration,
				"LOCATION: ",
				location,
				"OPT: ",
				"\"http://schemas.upnp.org/upnp/1/0/\"; ns=01",
				"01-NLS: ",
				gUpnpSdkNLSuuid,
				"NT: ",
				nt,
				"NTS: ",
				nts,
				X_USER_AGENT,
				"USN: ",
				usn,
				"Powerstate: ",
				PowerState,
				"SleepPeriod: ",
				SleepPeriod,
				"RegistrationState: ",
				RegistrationState);
		#else
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"Q"
				"sssdc"
				"sdc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"ssc"
				"sdc"
				"sdc"
				"sdcc",
				HTTPMETHOD_NOTIFY,
				"*",
				(size_t)1,
				"HOST: ",
				host,
				":",
				SSDP_PORT,
				"CACHE-CONTROL: max-age=",
				duration,
				"LOCATION: ",
				location,
				"NT: ",
				nt,
				"NTS: ",
				nts,
				"USN: ",
				usn,
				"Powerstate: ",
				PowerState,
				"SleepPeriod: ",
				SleepPeriod,
				"RegistrationState: ",
				RegistrationState);
		#endif /* UPNP_HAVE_OPTSSDP */
		} else {
		#ifdef UPNP_HAVE_OPTSSDP
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"Q"
				"sssdc"
				"sdc"
				"ssc"
				"ssc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"Xc"
				"sscc",
				HTTPMETHOD_NOTIFY,
				"*",
				(size_t)1,
				"HOST: ",
				host,
				":",
				SSDP_PORT,
				"CACHE-CONTROL: max-age=",
				duration,
				"LOCATION: ",
				location,
				"OPT: ",
				"\"http://schemas.upnp.org/upnp/1/0/\"; ns=01",
				"01-NLS: ",
				gUpnpSdkNLSuuid,
				"NT: ",
				nt,
				"NTS: ",
				nts,
				X_USER_AGENT,
				"USN: ",
				usn);
		#else
			ret_code = http_MakeMessage(&buf,
				1,
				1,
				"Q"
				"sssdc"
				"sdc"
				"ssc"
				"ssc"
				"ssc"
				"S"
				"sscc",
				HTTPMETHOD_NOTIFY,
				"*",
				(size_t)1,
				"HOST: ",
				host,
				":",
				SSDP_PORT,
				"CACHE-CONTROL: max-age=",
				duration,
				"LOCATION: ",
				location,
				"NT: ",
				nt,
				"NTS: ",
				nts,
				"USN: ",
				usn);
		#endif /* UPNP_HAVE_OPTSSDP */
		}
		if (ret_code)
			return;
	} else
		/* unknown msg */
		assert(0);
	/* return msg */
	*packet = membuffer_detach(&buf);
	membuffer_destroy(&buf);

	return;
}

int DeviceAdvertisement(char *DevType,
	int RootDev,
	char *Udn,
	char *Location,
	int Duration,
	int AddressFamily,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	struct sockaddr_storage __ss;
	struct sockaddr_in *DestAddr4 = (struct sockaddr_in *)&__ss;
	struct sockaddr_in6 *DestAddr6 = (struct sockaddr_in6 *)&__ss;
	/* char Mil_Nt[LINE_SIZE] */
	char Mil_Usn[LINE_SIZE];
	char *msgs[3];
	int ret_code = UPNP_E_OUTOF_MEMORY;
	int rc = 0;

	UpnpPrintf(UPNP_INFO,
		SSDP,
		__FILE__,
		__LINE__,
		"In function DeviceAdvertisement\n");
	msgs[0] = NULL;
	msgs[1] = NULL;
	msgs[2] = NULL;
	memset(&__ss, 0, sizeof(__ss));
	switch (AddressFamily) {
	case AF_INET:
		DestAddr4->sin_family = (sa_family_t)AF_INET;
		inet_pton(AF_INET, SSDP_IP, &DestAddr4->sin_addr);
		DestAddr4->sin_port = htons(SSDP_PORT);
		break;
	case AF_INET6:
		DestAddr6->sin6_family = (sa_family_t)AF_INET6;
		inet_pton(AF_INET6,
			(isUrlV6UlaGua(Location)) ? SSDP_IPV6_SITELOCAL
						  : SSDP_IPV6_LINKLOCAL,
			&DestAddr6->sin6_addr);
		DestAddr6->sin6_port = htons(SSDP_PORT);
		DestAddr6->sin6_scope_id = gIF_INDEX;
		break;
	default:
		UpnpPrintf(UPNP_CRITICAL,
			SSDP,
			__FILE__,
			__LINE__,
			"Invalid device address family.\n");
		ret_code = UPNP_E_INVALID_PARAM;
		goto error_handler;
	}
	/* If device is a root device, here we need to send 3 advertisements or
	 * reply */
	if (RootDev) {
		rc = snprintf(
			Mil_Usn, sizeof(Mil_Usn), "%s::upnp:rootdevice", Udn);
		if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
			goto error_handler;
		CreateServicePacket(MSGTYPE_ADVERTISEMENT,
			"upnp:rootdevice",
			Mil_Usn,
			Location,
			Duration,
			&msgs[0],
			AddressFamily,
			PowerState,
			SleepPeriod,
			RegistrationState);
	}
	/* both root and sub-devices need to send these two messages */
	CreateServicePacket(MSGTYPE_ADVERTISEMENT,
		Udn,
		Udn,
		Location,
		Duration,
		&msgs[1],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, DevType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	CreateServicePacket(MSGTYPE_ADVERTISEMENT,
		DevType,
		Mil_Usn,
		Location,
		Duration,
		&msgs[2],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	/* check error */
	if ((RootDev && msgs[0] == NULL) || msgs[1] == NULL ||
		msgs[2] == NULL) {
		goto error_handler;
	}
	/* send packets */
	if (RootDev) {
		/* send 3 msg types */
		ret_code = NewRequestHandler(
			(struct sockaddr *)&__ss, 3, &msgs[0]);
	} else { /* sub-device */

		/* send 2 msg types */
		ret_code = NewRequestHandler(
			(struct sockaddr *)&__ss, 2, &msgs[1]);
	}

error_handler:
	/* free msgs */
	free(msgs[0]);
	free(msgs[1]);
	free(msgs[2]);

	return ret_code;
}

int SendReply(struct sockaddr *DestAddr,
	char *DevType,
	int RootDev,
	char *Udn,
	char *Location,
	int Duration,
	int ByType,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	int ret_code = UPNP_E_OUTOF_MEMORY;
	char *msgs[2];
	int num_msgs;
	char Mil_Usn[LINE_SIZE];
	int i;
	int rc = 0;

	msgs[0] = NULL;
	msgs[1] = NULL;
	if (RootDev) {
		/* one msg for root device */
		num_msgs = 1;

		rc = snprintf(
			Mil_Usn, sizeof(Mil_Usn), "%s::upnp:rootdevice", Udn);
		if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
			goto error_handler;
		CreateServicePacket(MSGTYPE_REPLY,
			"upnp:rootdevice",
			Mil_Usn,
			Location,
			Duration,
			&msgs[0],
			(int)DestAddr->sa_family,
			PowerState,
			SleepPeriod,
			RegistrationState);
	} else {
		/* two msgs for embedded devices */
		num_msgs = 1;

		/*NK: FIX for extra response when someone searches by udn */
		if (!ByType) {
			CreateServicePacket(MSGTYPE_REPLY,
				Udn,
				Udn,
				Location,
				Duration,
				&msgs[0],
				(int)DestAddr->sa_family,
				PowerState,
				SleepPeriod,
				RegistrationState);
		} else {
			rc = snprintf(Mil_Usn,
				sizeof(Mil_Usn),
				"%s::%s",
				Udn,
				DevType);
			if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
				goto error_handler;
			CreateServicePacket(MSGTYPE_REPLY,
				DevType,
				Mil_Usn,
				Location,
				Duration,
				&msgs[0],
				(int)DestAddr->sa_family,
				PowerState,
				SleepPeriod,
				RegistrationState);
		}
	}
	/* check error */
	for (i = 0; i < num_msgs; i++) {
		if (msgs[i] == NULL) {
			goto error_handler;
		}
	}
	/* send msgs */
	ret_code = NewRequestHandler(DestAddr, num_msgs, msgs);

error_handler:
	for (i = 0; i < num_msgs; i++) {
		if (msgs[i] != NULL)
			free(msgs[i]);
	}

	return ret_code;
}

int DeviceReply(struct sockaddr *DestAddr,
	char *DevType,
	int RootDev,
	char *Udn,
	char *Location,
	int Duration,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	char *szReq[3], Mil_Nt[LINE_SIZE], Mil_Usn[LINE_SIZE];
	int RetVal = UPNP_E_OUTOF_MEMORY;
	int rc = 0;

	szReq[0] = NULL;
	szReq[1] = NULL;
	szReq[2] = NULL;
	/* create 2 or 3 msgs */
	if (RootDev) {
		/* 3 replies for root device */
		memset(Mil_Nt, 0, sizeof(Mil_Nt));
		strncpy(Mil_Nt, "upnp:rootdevice", sizeof(Mil_Nt) - 1);
		rc = snprintf(
			Mil_Usn, sizeof(Mil_Usn), "%s::upnp:rootdevice", Udn);
		if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
			goto error_handler;
		CreateServicePacket(MSGTYPE_REPLY,
			Mil_Nt,
			Mil_Usn,
			Location,
			Duration,
			&szReq[0],
			(int)DestAddr->sa_family,
			PowerState,
			SleepPeriod,
			RegistrationState);
	}
	rc = snprintf(Mil_Nt, sizeof(Mil_Nt), "%s", Udn);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Nt))
		goto error_handler;
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s", Udn);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	CreateServicePacket(MSGTYPE_REPLY,
		Mil_Nt,
		Mil_Usn,
		Location,
		Duration,
		&szReq[1],
		(int)DestAddr->sa_family,
		PowerState,
		SleepPeriod,
		RegistrationState);
	rc = snprintf(Mil_Nt, sizeof(Mil_Nt), "%s", DevType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Nt))
		goto error_handler;
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, DevType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	CreateServicePacket(MSGTYPE_REPLY,
		Mil_Nt,
		Mil_Usn,
		Location,
		Duration,
		&szReq[2],
		(int)DestAddr->sa_family,
		PowerState,
		SleepPeriod,
		RegistrationState);
	/* check error */
	if ((RootDev && szReq[0] == NULL) || szReq[1] == NULL ||
		szReq[2] == NULL) {
		goto error_handler;
	}
	/* send replies */
	if (RootDev) {
		RetVal = NewRequestHandler(DestAddr, 3, szReq);
	} else {
		RetVal = NewRequestHandler(DestAddr, 2, &szReq[1]);
	}

error_handler:
	/* free */
	free(szReq[0]);
	free(szReq[1]);
	free(szReq[2]);

	return RetVal;
}

int ServiceAdvertisement(char *Udn,
	char *ServType,
	char *Location,
	int Duration,
	int AddressFamily,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	char Mil_Usn[LINE_SIZE];
	char *szReq[1];
	int RetVal = UPNP_E_OUTOF_MEMORY;
	struct sockaddr_storage __ss;
	struct sockaddr_in *DestAddr4 = (struct sockaddr_in *)&__ss;
	struct sockaddr_in6 *DestAddr6 = (struct sockaddr_in6 *)&__ss;
	int rc = 0;

	memset(&__ss, 0, sizeof(__ss));
	szReq[0] = NULL;
	switch (AddressFamily) {
	case AF_INET:
		DestAddr4->sin_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET, SSDP_IP, &DestAddr4->sin_addr);
		DestAddr4->sin_port = htons(SSDP_PORT);
		break;
	case AF_INET6:
		DestAddr6->sin6_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET6,
			(isUrlV6UlaGua(Location)) ? SSDP_IPV6_SITELOCAL
						  : SSDP_IPV6_LINKLOCAL,
			&DestAddr6->sin6_addr);
		DestAddr6->sin6_port = htons(SSDP_PORT);
		DestAddr6->sin6_scope_id = gIF_INDEX;
		break;
	default:
		UpnpPrintf(UPNP_CRITICAL,
			SSDP,
			__FILE__,
			__LINE__,
			"Invalid device address family.\n");
	}
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, ServType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	/* CreateServiceRequestPacket(1,szReq[0],Mil_Nt,Mil_Usn,
	 * Server,Location,Duration); */
	CreateServicePacket(MSGTYPE_ADVERTISEMENT,
		ServType,
		Mil_Usn,
		Location,
		Duration,
		&szReq[0],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	if (szReq[0] == NULL) {
		goto error_handler;
	}
	RetVal = NewRequestHandler((struct sockaddr *)&__ss, 1, szReq);

error_handler:
	free(szReq[0]);

	return RetVal;
}

int ServiceReply(struct sockaddr *DestAddr,
	char *ServType,
	char *Udn,
	char *Location,
	int Duration,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	char Mil_Usn[LINE_SIZE];
	char *szReq[1];
	int RetVal = UPNP_E_OUTOF_MEMORY;
	int rc = 0;

	szReq[0] = NULL;
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, ServType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	CreateServicePacket(MSGTYPE_REPLY,
		ServType,
		Mil_Usn,
		Location,
		Duration,
		&szReq[0],
		(int)DestAddr->sa_family,
		PowerState,
		SleepPeriod,
		RegistrationState);
	if (szReq[0] == NULL)
		goto error_handler;
	RetVal = NewRequestHandler(DestAddr, 1, szReq);

error_handler:
	free(szReq[0]);

	return RetVal;
}

int ServiceShutdown(char *Udn,
	char *ServType,
	char *Location,
	int Duration,
	int AddressFamily,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	char Mil_Usn[LINE_SIZE];
	char *szReq[1];
	struct sockaddr_storage __ss;
	struct sockaddr_in *DestAddr4 = (struct sockaddr_in *)&__ss;
	struct sockaddr_in6 *DestAddr6 = (struct sockaddr_in6 *)&__ss;
	int RetVal = UPNP_E_OUTOF_MEMORY;
	int rc = 0;

	memset(&__ss, 0, sizeof(__ss));
	szReq[0] = NULL;
	switch (AddressFamily) {
	case AF_INET:
		DestAddr4->sin_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET, SSDP_IP, &DestAddr4->sin_addr);
		DestAddr4->sin_port = htons(SSDP_PORT);
		break;
	case AF_INET6:
		DestAddr6->sin6_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET6,
			(isUrlV6UlaGua(Location)) ? SSDP_IPV6_SITELOCAL
						  : SSDP_IPV6_LINKLOCAL,
			&DestAddr6->sin6_addr);
		DestAddr6->sin6_port = htons(SSDP_PORT);
		DestAddr6->sin6_scope_id = gIF_INDEX;
		break;
	default:
		UpnpPrintf(UPNP_CRITICAL,
			SSDP,
			__FILE__,
			__LINE__,
			"Invalid device address family.\n");
	}
	/* sprintf(Mil_Nt,"%s",ServType); */
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, ServType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	/* CreateServiceRequestPacket(0,szReq[0],Mil_Nt,Mil_Usn,
	 * Server,Location,Duration); */
	CreateServicePacket(MSGTYPE_SHUTDOWN,
		ServType,
		Mil_Usn,
		Location,
		Duration,
		&szReq[0],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	if (szReq[0] == NULL)
		goto error_handler;
	RetVal = NewRequestHandler((struct sockaddr *)&__ss, 1, szReq);

error_handler:
	free(szReq[0]);

	return RetVal;
}

int DeviceShutdown(char *DevType,
	int RootDev,
	char *Udn,
	char *Location,
	int Duration,
	int AddressFamily,
	int PowerState,
	int SleepPeriod,
	int RegistrationState)
{
	struct sockaddr_storage __ss;
	struct sockaddr_in *DestAddr4 = (struct sockaddr_in *)&__ss;
	struct sockaddr_in6 *DestAddr6 = (struct sockaddr_in6 *)&__ss;
	char *msgs[3];
	char Mil_Usn[LINE_SIZE];
	int ret_code = UPNP_E_OUTOF_MEMORY;
	int rc = 0;

	msgs[0] = NULL;
	msgs[1] = NULL;
	msgs[2] = NULL;
	memset(&__ss, 0, sizeof(__ss));
	switch (AddressFamily) {
	case AF_INET:
		DestAddr4->sin_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET, SSDP_IP, &DestAddr4->sin_addr);
		DestAddr4->sin_port = htons(SSDP_PORT);
		break;
	case AF_INET6:
		DestAddr6->sin6_family = (sa_family_t)AddressFamily;
		inet_pton(AF_INET6,
			(isUrlV6UlaGua(Location)) ? SSDP_IPV6_SITELOCAL
						  : SSDP_IPV6_LINKLOCAL,
			&DestAddr6->sin6_addr);
		DestAddr6->sin6_port = htons(SSDP_PORT);
		DestAddr6->sin6_scope_id = gIF_INDEX;
		break;
	default:
		UpnpPrintf(UPNP_CRITICAL,
			SSDP,
			__FILE__,
			__LINE__,
			"Invalid device address family.\n");
	}
	/* root device has one extra msg */
	if (RootDev) {
		rc = snprintf(
			Mil_Usn, sizeof(Mil_Usn), "%s::upnp:rootdevice", Udn);
		if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
			goto error_handler;
		CreateServicePacket(MSGTYPE_SHUTDOWN,
			"upnp:rootdevice",
			Mil_Usn,
			Location,
			Duration,
			&msgs[0],
			AddressFamily,
			PowerState,
			SleepPeriod,
			RegistrationState);
	}
	UpnpPrintf(UPNP_INFO,
		SSDP,
		__FILE__,
		__LINE__,
		"In function DeviceShutdown\n");
	/* both root and sub-devices need to send these two messages */
	CreateServicePacket(MSGTYPE_SHUTDOWN,
		Udn,
		Udn,
		Location,
		Duration,
		&msgs[1],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	rc = snprintf(Mil_Usn, sizeof(Mil_Usn), "%s::%s", Udn, DevType);
	if (rc < 0 || (unsigned int)rc >= sizeof(Mil_Usn))
		goto error_handler;
	CreateServicePacket(MSGTYPE_SHUTDOWN,
		DevType,
		Mil_Usn,
		Location,
		Duration,
		&msgs[2],
		AddressFamily,
		PowerState,
		SleepPeriod,
		RegistrationState);
	/* check error */
	if ((RootDev && msgs[0] == NULL) || msgs[1] == NULL ||
		msgs[2] == NULL) {
		goto error_handler;
	}
	/* send packets */
	if (RootDev) {
		/* send 3 msg types */
		ret_code = NewRequestHandler(
			(struct sockaddr *)&__ss, 3, &msgs[0]);
	} else {
		/* sub-device */
		/* send 2 msg types */
		ret_code = NewRequestHandler(
			(struct sockaddr *)&__ss, 2, &msgs[1]);
	}

error_handler:
	/* free msgs */
	free(msgs[0]);
	free(msgs[1]);
	free(msgs[2]);

	return ret_code;
}
	#endif /* EXCLUDE_SSDP */
#endif	       /* INCLUDE_DEVICE_APIS */

/* @} SSDPlib */
