#pragma once
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "obb.h"
#include <sdk/sdk.h>
#include <sdk/math/math.h>

struct wallcheck_geometry_t
{
	std::vector<rbx::obb> obstacles;
	std::vector<rbx::obb> radar_geometry;
	std::vector<std::uint32_t> radar_geometry_colors;
};

class c_wallcheck final {
public:
	c_wallcheck() = default;
	~c_wallcheck() = default;

	bool cache_workspace();
	std::shared_ptr<const wallcheck_geometry_t> get_snapshot() const;

	bool is_visible(const math::vector3& origin, const math::vector3& target);
	void draw_debug();
private:
	void find_valid_parts(const std::vector<rbx::instance_t>& instances, std::vector<rbx::primitive_t>& validParts, std::int32_t depth, wallcheck_geometry_t& geometry);

	mutable std::mutex snapshot_mtx_;
	std::shared_ptr<const wallcheck_geometry_t> snapshot_;

	std::mutex build_mtx_;
	std::uint64_t last_signature_{ 0 };
	std::chrono::steady_clock::time_point last_build_{};
};

inline std::unique_ptr<c_wallcheck> wallcheck = std::make_unique<c_wallcheck>();
