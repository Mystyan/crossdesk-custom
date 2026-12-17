/*
 * @Author: DI JUNKUN
 * @Date: 2026-09-26
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _NET_TRAFFIC_STATS_CACHE_H_
#define _NET_TRAFFIC_STATS_CACHE_H_

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

#include "minirtc.h"
#include "runtime/connection_latency.h"

namespace crossdesk::gui_detail {

// Fields are independent observations and may come from different reports.
// Relaxed accesses keep scalar fields safe without publishing other state;
// codec names and the selected endpoint pair are copied under one mutex.
class NetTrafficStatsCache {
  static_assert(std::atomic<uint32_t>::is_always_lock_free &&
                    std::atomic<float>::is_always_lock_free &&
                    std::atomic<double>::is_always_lock_free &&
                    std::atomic<bool>::is_always_lock_free,
                "Network statistics require lock-free scalar atomics");

 public:
  using Clock = std::chrono::steady_clock;

  struct VideoCodecNames {
    std::string remote_encoder;
    std::string local_decoder;
    std::string hevc_timeout_stream;
  };

  void StoreRemoteVideoEncoder(const std::string& encoder, const std::string& hevc_timeout_stream) {
    std::lock_guard lock(text_mutex_);
    codecs_.remote_encoder = encoder;
    codecs_.hevc_timeout_stream = hevc_timeout_stream;
  }

  VideoCodecNames LoadVideoCodecs() const {
    std::lock_guard lock(text_mutex_);
    return codecs_;
  }

  void Store(const MiniRtcNetTrafficStats& stats) {
    {
      std::lock_guard lock(text_mutex_);
      local_endpoint_.assign(stats.local_endpoint,
          strnlen(stats.local_endpoint, sizeof(stats.local_endpoint)));
      remote_endpoint_.assign(stats.remote_endpoint,
          strnlen(stats.remote_endpoint, sizeof(stats.remote_endpoint)));
      local_encoder_.assign(
          stats.video_encoder,
          strnlen(stats.video_encoder, sizeof(stats.video_encoder)));
      codecs_.local_decoder.assign(
          stats.video_decoder,
          strnlen(stats.video_decoder, sizeof(stats.video_decoder)));
      nat_mapping_.assign(stats.nat_mapping,
                          strnlen(stats.nat_mapping, sizeof(stats.nat_mapping)));
      nat_port_pattern_.assign(
          stats.nat_port_pattern,
          strnlen(stats.nat_port_pattern, sizeof(stats.nat_port_pattern)));
      nat_filtering_.assign(
          stats.nat_filtering,
          strnlen(stats.nat_filtering, sizeof(stats.nat_filtering)));
    }
    video_inbound_stats_.Store(stats.video_inbound_stats);
    video_outbound_stats_.Store(stats.video_outbound_stats);
    audio_inbound_stats_.Store(stats.audio_inbound_stats);
    audio_outbound_stats_.Store(stats.audio_outbound_stats);
    data_inbound_stats_.Store(stats.data_inbound_stats);
    data_outbound_stats_.Store(stats.data_outbound_stats);
    total_inbound_stats_.Store(stats.total_inbound_stats);
    total_outbound_stats_.Store(stats.total_outbound_stats);
    srtp_active_.store(stats.srtp_active, std::memory_order_relaxed);
    rtt_ms_.store(stats.rtt_ms, std::memory_order_relaxed);
    nat_port_step_.store(stats.nat_port_step, std::memory_order_relaxed);
    nat_samples_.store(stats.nat_samples, std::memory_order_relaxed);
    nat_level_.store(stats.nat_level, std::memory_order_relaxed);
    ice_setup_ms_.store(stats.ice_setup_ms, std::memory_order_relaxed);
    udp_punch_enabled_.store(stats.udp_punch_enabled,
                             std::memory_order_relaxed);
    udp_punch_attempted_.store(stats.udp_punch_attempted,
                               std::memory_order_relaxed);
    udp_punch_upgraded_.store(stats.udp_punch_upgraded,
                              std::memory_order_relaxed);
    tcp_punch_enabled_.store(stats.tcp_punch_enabled,
                             std::memory_order_relaxed);
    tcp_punch_ready_.store(stats.tcp_punch_ready,
                           std::memory_order_relaxed);
    tcp_punch_connected_.store(stats.tcp_punch_connected,
                               std::memory_order_relaxed);
    connection_latency_.Update(stats.rtt_ms);
    last_report_ms_.store(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            Clock::now().time_since_epoch()).count(),
        std::memory_order_relaxed);
  }

  MiniRtcNetTrafficStats Load() const {
    MiniRtcNetTrafficStats stats{};
    {
      std::lock_guard lock(text_mutex_);
      local_endpoint_.copy(stats.local_endpoint, sizeof(stats.local_endpoint) - 1);
      remote_endpoint_.copy(stats.remote_endpoint, sizeof(stats.remote_endpoint) - 1);
      local_encoder_.copy(stats.video_encoder, sizeof(stats.video_encoder) - 1);
      codecs_.local_decoder.copy(stats.video_decoder, sizeof(stats.video_decoder) - 1);
      nat_mapping_.copy(stats.nat_mapping, sizeof(stats.nat_mapping) - 1);
      nat_port_pattern_.copy(stats.nat_port_pattern,
                             sizeof(stats.nat_port_pattern) - 1);
      nat_filtering_.copy(stats.nat_filtering,
                          sizeof(stats.nat_filtering) - 1);
    }
    stats.video_inbound_stats = video_inbound_stats_.Load();
    stats.video_outbound_stats = video_outbound_stats_.Load();
    stats.audio_inbound_stats = audio_inbound_stats_.Load();
    stats.audio_outbound_stats = audio_outbound_stats_.Load();
    stats.data_inbound_stats = data_inbound_stats_.Load();
    stats.data_outbound_stats = data_outbound_stats_.Load();
    stats.total_inbound_stats = total_inbound_stats_.Load();
    stats.total_outbound_stats = total_outbound_stats_.Load();
    stats.srtp_active = srtp_active_.load(std::memory_order_relaxed);
    stats.rtt_ms = rtt_ms_.load(std::memory_order_relaxed);
    stats.nat_port_step = nat_port_step_.load(std::memory_order_relaxed);
    stats.nat_samples = nat_samples_.load(std::memory_order_relaxed);
    stats.nat_level = nat_level_.load(std::memory_order_relaxed);
    stats.ice_setup_ms = ice_setup_ms_.load(std::memory_order_relaxed);
    stats.udp_punch_enabled =
        udp_punch_enabled_.load(std::memory_order_relaxed);
    stats.udp_punch_attempted =
        udp_punch_attempted_.load(std::memory_order_relaxed);
    stats.udp_punch_upgraded =
        udp_punch_upgraded_.load(std::memory_order_relaxed);
    stats.tcp_punch_enabled =
        tcp_punch_enabled_.load(std::memory_order_relaxed);
    stats.tcp_punch_ready = tcp_punch_ready_.load(std::memory_order_relaxed);
    stats.tcp_punch_connected =
        tcp_punch_connected_.load(std::memory_order_relaxed);
    return stats;
  }

  uint32_t DataOutboundBitrate() const {
    return data_outbound_stats_.bitrate.load(std::memory_order_relaxed);
  }

  std::optional<double> SmoothedRttMs(
      ConnectionLatencyStats::Clock::time_point now =
          ConnectionLatencyStats::Clock::now()) const {
    return connection_latency_.Get(now);
  }

  void ResetLatency() { connection_latency_.Reset(); }

  bool HasRecentReport(Clock::time_point now = Clock::now()) const {
    const auto last_report = last_report_ms_.load(std::memory_order_relaxed);
    const auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            now.time_since_epoch()).count();
    return last_report > 0 && now_ms - last_report < 3000;
  }

  void Reset() {
    Store(MiniRtcNetTrafficStats{});
    {
      std::lock_guard lock(text_mutex_);
      codecs_ = {};
    }
    ResetLatency();
    last_report_ms_.store(0, std::memory_order_relaxed);
  }

 private:
  struct InboundStats {
    void Store(const MiniRtcInboundStats& stats) {
      bitrate.store(stats.bitrate, std::memory_order_relaxed);
      rtp_packet_count.store(stats.rtp_packet_count, std::memory_order_relaxed);
      loss_rate.store(stats.loss_rate, std::memory_order_relaxed);
    }

    MiniRtcInboundStats Load() const {
      return {bitrate.load(std::memory_order_relaxed),
              rtp_packet_count.load(std::memory_order_relaxed),
              loss_rate.load(std::memory_order_relaxed)};
    }

    std::atomic<uint32_t> bitrate{0};
    std::atomic<uint32_t> rtp_packet_count{0};
    std::atomic<float> loss_rate{0};
  };

  struct OutboundStats {
    void Store(const MiniRtcOutboundStats& stats) {
      bitrate.store(stats.bitrate, std::memory_order_relaxed);
      rtp_packet_count.store(stats.rtp_packet_count, std::memory_order_relaxed);
    }

    MiniRtcOutboundStats Load() const {
      return {bitrate.load(std::memory_order_relaxed),
              rtp_packet_count.load(std::memory_order_relaxed)};
    }

    std::atomic<uint32_t> bitrate{0};
    std::atomic<uint32_t> rtp_packet_count{0};
  };

  InboundStats video_inbound_stats_;
  OutboundStats video_outbound_stats_;
  InboundStats audio_inbound_stats_;
  OutboundStats audio_outbound_stats_;
  InboundStats data_inbound_stats_;
  OutboundStats data_outbound_stats_;
  InboundStats total_inbound_stats_;
  OutboundStats total_outbound_stats_;
  std::atomic<bool> srtp_active_{false};
  std::atomic<double> rtt_ms_{-1};
  std::atomic<int32_t> nat_port_step_{0};
  std::atomic<int32_t> nat_samples_{0};
  std::atomic<int32_t> nat_level_{0};
  std::atomic<uint32_t> ice_setup_ms_{0};
  std::atomic<bool> udp_punch_enabled_{false};
  std::atomic<bool> udp_punch_attempted_{false};
  std::atomic<bool> udp_punch_upgraded_{false};
  std::atomic<bool> tcp_punch_enabled_{false};
  std::atomic<bool> tcp_punch_ready_{false};
  std::atomic<bool> tcp_punch_connected_{false};
  std::atomic<int64_t> last_report_ms_{0};
  ConnectionLatencyStats connection_latency_;
  mutable std::mutex text_mutex_;
  std::string local_encoder_;
  std::string local_endpoint_;
  std::string remote_endpoint_;
  std::string nat_mapping_;
  std::string nat_port_pattern_;
  std::string nat_filtering_;
  VideoCodecNames codecs_;
};

}  // namespace crossdesk::gui_detail

#endif
