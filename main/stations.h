#pragma once
// Vietnamese radio. Addresses ending in .m3u8 are HLS with AAC, the others
// are endless MP3 streams. Plain HTTP where the station offers it: it saves
// the board a TLS session.
namespace desk {
struct Station {
    const char *name, *url;
};
inline constexpr Station stations[] = {
    {"VOV1", "http://audio-lss.vov.vn/live/vov1.m3u8"},
    {"VOV2", "http://audio-lss.vov.vn/live/vov2.m3u8"},
    {"VOV3", "http://audio-lss.vov.vn/live/vov3.m3u8"},
    {"VOV4", "http://audio-lss.vov.vn/live/vov4.m3u8"},
    {"VOV5", "http://audio-lss.vov.vn/live/vov5.m3u8"},
    {"GT Hà Nội", "http://play.vovgiaothong.vn/live/gthn/playlist.m3u8"},
    {"GT TP.HCM", "http://play.vovgiaothong.vn/live/gthcm/playlist.m3u8"},
    {"GT Mê Kông", "https://str.vov.gov.vn/vovlive/vovgtMeKong.sdp_aac/playlist.m3u8"},
    {"Hà Nội 90", "http://14.162.146.90:8000/HANOI90"},
    {"Hà Nội 96", "http://222.252.21.96:8000/HANOI96"},
    {"Hải Phòng", "http://cdn.thhp.vn/live/285c1421f29d05045909836b37313898e2f/playlist.m3u8"},
    {"Đồng Tháp", "https://618b88f69e53b.streamlock.net/THDTR/thdtradio/playlist.m3u8"},
};
constexpr int stationCount = sizeof stations / sizeof *stations;
} // namespace desk
