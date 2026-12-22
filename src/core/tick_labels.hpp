#pragma once
// Internal locator/formatters that tie labels to tick locations. Unlike the
// index-based FixedFormatter they stay right when the ticks are changed later.
#include <cmath>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "graphlib/ticker.hpp"

namespace graphlib::detail {

/// Labels given with set_xticks/set_yticks: the FuncFormatter over a
/// {location: label} dict that Axis.set_ticklabels installs.
class TickLabelFormatter final : public Formatter {
public:
    TickLabelFormatter(std::span<const double> locs, const std::vector<std::string>& labels) {
        for (size_t i = 0; i < locs.size(); ++i) {
            labels_[locs[i]] = labels[i];
        }
    }
    [[nodiscard]] std::vector<std::string> format_ticks(std::span<const double> locs, double,
                                                        double) const override {
        std::vector<std::string> out;
        out.reserve(locs.size());
        for (const double loc : locs) {
            const auto it = labels_.find(loc);
            out.push_back(it == labels_.end() ? std::string() : it->second);
        }
        return out;
    }

private:
    std::map<double, std::string> labels_;
};

/// Category names in first-seen order; the index is the position on the axis
/// (category.UnitData). Shared by an axis, its locator and its formatter.
using Categories = std::shared_ptr<std::vector<std::string>>;

/// Port of category.StrCategoryLocator: one tick per category.
class CategoryLocator final : public Locator {
public:
    explicit CategoryLocator(Categories categories) : categories_(std::move(categories)) {}
    [[nodiscard]] std::vector<double> tick_values(double, double) const override {
        std::vector<double> out(categories_->size());
        for (size_t i = 0; i < out.size(); ++i) {
            out[i] = static_cast<double>(i);
        }
        return out;
    }

private:
    Categories categories_;
};

/// Port of category.StrCategoryFormatter: the category at the rounded location.
class CategoryFormatter final : public Formatter {
public:
    explicit CategoryFormatter(Categories categories) : categories_(std::move(categories)) {}
    [[nodiscard]] std::vector<std::string> format_ticks(std::span<const double> locs, double,
                                                        double) const override {
        std::vector<std::string> out;
        out.reserve(locs.size());
        for (const double loc : locs) {
            const double index = std::nearbyint(loc);
            const bool known = index >= 0.0 && index < static_cast<double>(categories_->size());
            out.push_back(known ? (*categories_)[static_cast<size_t>(index)] : std::string());
        }
        return out;
    }

private:
    Categories categories_;
};

} // namespace graphlib::detail
