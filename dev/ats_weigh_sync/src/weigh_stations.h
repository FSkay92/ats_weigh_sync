#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace WeighSync {

struct Station {
    std::string id;
    double x = 0.0;
    double y = 0.0; // opcional, útil se quiseres diferenciar rampas/viadutos
    double z = 0.0;
    float expected_heading_turns = 0.0f; // 0.0..1.0 (0.25 = 90 deg)
    double trigger_radius_m = 260.0;
    float heading_tolerance_deg = 25.0f;
    bool check_altitude = false;
    double altitude_tolerance_m = 25.0;
};

struct MatchResult {
    bool matched = false;
    size_t index = 0;
    double distance_m = 0.0;
    float heading_diff_deg = 0.0f;
};

inline double NormalizeTurns(double turns) {
    double r = std::fmod(turns, 1.0);
    if (r < 0.0) {
        r += 1.0;
    }
    return r;
}

inline float ShortestAngleDiffDeg(float heading_a_turns, float heading_b_turns) {
    double diff_turns = NormalizeTurns(heading_a_turns) - NormalizeTurns(heading_b_turns);
    if (diff_turns > 0.5) {
        diff_turns -= 1.0;
    }
    if (diff_turns < -0.5) {
        diff_turns += 1.0;
    }
    return static_cast<float>(std::fabs(diff_turns) * 360.0);
}

inline MatchResult FindActiveStation(
    const std::vector<Station>& stations,
    double truck_x,
    double truck_y,
    double truck_z,
    float truck_heading_turns
) {
    MatchResult best{};
    double best_dist = 1e30;

    for (size_t i = 0; i < stations.size(); ++i) {
        const Station& s = stations[i];

        const double dx = s.x - truck_x;
        const double dz = s.z - truck_z;
        const double dist_xz = std::sqrt(dx * dx + dz * dz);
        if (dist_xz > s.trigger_radius_m) {
            continue;
        }

        if (s.check_altitude) {
            const double dy = std::fabs(s.y - truck_y);
            if (dy > s.altitude_tolerance_m) {
                continue;
            }
        }

        const float h_diff = ShortestAngleDiffDeg(truck_heading_turns, s.expected_heading_turns);
        if (h_diff > s.heading_tolerance_deg) {
            continue;
        }

        if (dist_xz < best_dist) {
            best_dist = dist_xz;
            best.matched = true;
            best.index = i;
            best.distance_m = dist_xz;
            best.heading_diff_deg = h_diff;
        }
    }

    return best;
}

// Lista inicial para Fase 1 (diagnóstico). Substitui/expande com as coordenadas reais
// e o sentido (heading em voltas) validados em jogo.
inline std::vector<Station> DefaultOfficialStations() {
    return {
        {
            "us_ref_sample",
            -92921.2,
            0.0,
            -60742.7,
            0.0f,
            260.0,
            25.0f,
            false,
            25.0
        }
    };
}

} // namespace WeighSync
