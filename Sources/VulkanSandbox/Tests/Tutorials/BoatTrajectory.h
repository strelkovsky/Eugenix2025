#pragma once

#include "BoatTurnPlan.h"
#include <deque>
#include <vector>

namespace Eugenix::Vulkan::Tutorial
{
    // One trace per hull and per planned leg, in world XZ. Never feed these
    // measurements back into the helm or the intersection scheduler.
    struct BoatTrajectory
    {
        using Point = glm::vec2;
        static constexpr size_t capacity = 256;
        static constexpr float spacing = .025f;

        std::vector<Point> plan;
        std::deque<Point> trail;
        Point tip{}, nearest{}, worst{}, reference{};
        float error{}, peak{}, curvature{}, peakCurvature{};
        double squares{};
        unsigned samples{};

        float rms() const { return samples ? float(std::sqrt(squares / samples)) : 0.f; }
        static float radius(float bend) { return bend > 1e-4f ? 1.f / bend : 0.f; }

        Point project(Point p) const
        {
            if (plan.empty())
                return p;

            Point result = plan.front();
            float best = glm::dot(result - p, result - p);
            for (size_t i = 1; i < plan.size(); ++i)
            {
                const Point a = plan[i - 1], d = plan[i] - a;
                const float length2 = glm::dot(d, d);
                if (length2 < 1e-12f)
                    continue;
                const Point q = a + d * std::clamp(glm::dot(p - a, d) / length2, 0.f, 1.f);
                const float square = glm::dot(q - p, q - p);
                if (square < best)
                {
                    best = square;
                    result = q;
                }
            }
            return result;
        }

        // Resample by distance, not time. A stopped boat must not accumulate
        // samples and a long physics step may cross several stations.
        void observe(Point point)
        {
            if (trail.empty())
            {
                append(point);
                tip = point;
            }
            const float length = glm::distance(tip, point);
            if (length > 0.f)
            {
                while (untilNext <= length)
                {
                    append(glm::mix(tip, point, float(untilNext / length)));
                    untilNext += spacing;
                }
                untilNext -= length;
                tip = point;
            }
        }

        void measure()
        {
            nearest = project(tip);
            error = deviation(tip, nearest);
        }

      private:
        double untilNext = spacing;

        float deviation(Point point, Point q)
        {
            const float value = glm::distance(q, point);
            if (value > peak)
            {
                worst = point;
                reference = q;
                peak = value;
            }
            return value;
        }

        void append(Point point)
        {
            if (trail.size() == capacity)
                trail.pop_front();
            trail.push_back(point);

            if (!plan.empty())
            {
                const float value = deviation(point, project(point));
                squares += double(value) * value;
                ++samples;
            }

            // Estimate the circumradius over a 0.1 U window. A reversal
            // through a stop has no meaningful turning circle.
            const size_t n = trail.size();
            if (n >= 5)
            {
                const Point a = trail[n - 5], b = trail[n - 3];
                curvature = glm::distance(a, point) > spacing ? BoatTurnPlan::bend(a, b, point) : 0.f;
                peakCurvature = std::max(peakCurvature, curvature);
            }
        }
    };
} // namespace Eugenix::Vulkan::Tutorial
