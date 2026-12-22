#pragma once

#include <Arduino.h>
#include <stdint.h>

struct SpotifyTrack {
  String title;
  String artist;
  String albumArtUrl;
  bool isPlaying = false;
  uint32_t progressMs = 0;
  uint32_t durationMs = 0;
  bool hasTrack = false;
};

enum class SpotifyStatus {
  Ok,
  NoContent,
  WifiDisconnected,
  NotConfigured,
  AuthFailed,
  RateLimited,
  HttpError,
  ParseError
};

const char* spotifyStatusToString(SpotifyStatus status);

class SpotifyService {
 public:
  void begin(const char* clientId,
             const char* clientSecret,
             const char* refreshToken);

  bool refreshAccessToken();
  SpotifyStatus fetchCurrentlyPlaying(SpotifyTrack& outTrack);
  bool downloadAlbumArtJpeg(const String& url,
                            uint8_t** outBuffer,
                            size_t& outSize,
                            size_t maxBytes);

  bool hasValidToken() const;
  bool isRateLimited() const;
  uint32_t getRateLimitRemainingMs() const;
  int getLastHttpCode() const { return _lastHttpCode; }

 private:
  SpotifyStatus fetchCurrentlyPlayingInternal(SpotifyTrack& outTrack,
                                              bool allowRetryOn401);
  bool parseTrackResponse(Stream& stream, SpotifyTrack& outTrack);

  static String base64Encode(const String& input);
  static String urlEncode(const String& input);

  String _clientId;
  String _clientSecret;
  String _refreshToken;
  String _accessToken;

  uint32_t _tokenExpiresAtMs = 0;
  bool _hasToken = false;

  uint32_t _rateLimitedUntilMs = 0;
  bool _rateLimited = false;

  int _lastHttpCode = 0;
};
