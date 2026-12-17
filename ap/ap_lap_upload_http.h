#ifndef AP_LAP_UPLOAD_HTTP_H
#define AP_LAP_UPLOAD_HTTP_H

#include <chrono>
#include <string>
#include <vector>

namespace ap_lap_upload
{
struct Endpoint
{
	const char *host;
	const char *port;
	bool relic = false;
	bool logic = false;
};

inline constexpr char kPath[] = "/api/ctr/lap-uploads/v1";
inline constexpr char kMediaType[] = "application/vnd.ctr.lap-upload";
inline constexpr char kConsent[] = "1";

std::string ManualLapToken();

// Returns the HTTP status, or zero if no trusted response was received.
int Post(const Endpoint &endpoint, const std::string &key, const std::vector<unsigned char> &body,
         std::chrono::milliseconds timeout = std::chrono::seconds(15));
}

#endif
