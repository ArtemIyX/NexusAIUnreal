#pragma once

#include "NexusRuntimeSupport/FallibleOwner.h"
#include "Spatial/SpatialPoint.h"
#include "Spatial/SpatialStatus.h"
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::Spatial
{
struct FSpatialProgramLimits
{
	static constexpr std::size_t MaxInputs = 16;
	static constexpr std::size_t MaxBranches = 8;
	static constexpr std::size_t MaxStages = 96;
	static constexpr std::size_t MaxCandidates = 128;
	static constexpr std::size_t MaxMetrics = 16;
	static constexpr std::size_t MaxFilterDepth = 8;
	static constexpr std::size_t MaxResults = 16;
	static constexpr std::size_t MaxRays = 1024;
	static constexpr std::size_t MaxSearchNodes = 2048;
	static constexpr std::size_t MaxPointSet = 128;
	static constexpr std::size_t MaxBytes = 8192;
	static constexpr std::uint8_t NoSlot = 255;
};

enum class ESpatialProgramInputKind : std::uint8_t { Point, PointSet, Scalar };
enum class ESpatialProgramOp : std::uint8_t
{
	GeneratePoint, GeneratePointSet, GenerateRing, GenerateGrid,
	Offset, Deduplicate, Project,
	MeasureDistance, MeasureHeight, MeasurePathDistance, MeasureVisibility, MeasureCustom,
	BeginAll, BeginAny, BeginNot, EndGroup, FilterRange, Score
};
enum class ESpatialProgramReduction : std::uint8_t { Minimum, Maximum, Mean };
enum class ESpatialProgramCurve : std::uint8_t { Linear, Square, SmoothStep };

struct FSpatialProgramInputSlot
{
	std::uint32_t Id = 0;
	ESpatialProgramInputKind Kind = ESpatialProgramInputKind::Point;
};

struct FSpatialProgramStage
{
	std::uint32_t Id = 0;
	ESpatialProgramOp Op = ESpatialProgramOp::GeneratePoint;
	std::uint8_t Input = FSpatialProgramLimits::NoSlot;
	std::uint8_t Metric = FSpatialProgramLimits::NoSlot;
	std::uint8_t Parameter = FSpatialProgramLimits::NoSlot;
	ESpatialProgramReduction Reduction = ESpatialProgramReduction::Minimum;
	ESpatialProgramCurve Curve = ESpatialProgramCurve::Linear;
	bool bInverse = false;
	std::uint16_t Count = 0;
	// Offset uses A/B/C. Ring/Grid use A radius/spacing and Count samples/width.
	// Filters and scores use A/B for the range and scores use C for weight.
	double A = 0.0, B = 0.0, C = 0.0;
	std::uint32_t ExtensionId = 0;
	std::uint16_t ExtensionVersion = 0;
};

struct FSpatialProgramBranch
{
	std::uint16_t FirstStage = 0;
	std::uint16_t StageCount = 0;
};

struct FSpatialProgramDefinition
{
	std::uint64_t Id = 0;
	std::uint64_t Revision = 0;
	std::uint16_t CandidateLimit = 128;
	std::uint16_t ResultLimit = 3;
	std::uint16_t RayLimit = 128;
	std::uint16_t SearchNodeLimit = 2048;
	std::span<const FSpatialProgramInputSlot> Inputs;
	std::span<const FSpatialProgramBranch> Branches;
	std::span<const FSpatialProgramStage> Stages;
};

struct FSpatialProgramDiagnostic
{
	ESpatialStatus Status = ESpatialStatus::Ready;
	std::uint32_t StageId = 0;
};

class FSpatialProgram;
using FSpatialProgramLease = RuntimeSupport::TShared<const FSpatialProgram>;

class NEXUSSPATIAL_API FSpatialProgram
{
	struct FConstructionToken { private: friend class FSpatialProgram; FConstructionToken() noexcept = default; };
public:
	static constexpr std::uint16_t FormatVersion = 1;
	explicit FSpatialProgram(FConstructionToken) noexcept;
	~FSpatialProgram();
	FSpatialProgram(const FSpatialProgram&) = delete;
	FSpatialProgram& operator=(const FSpatialProgram&) = delete;

	[[nodiscard]] static FSpatialProgramDiagnostic Cook(const FSpatialProgramDefinition& Definition, FSpatialProgramLease& Out) noexcept;
	[[nodiscard]] static FSpatialProgramDiagnostic Decode(std::span<const std::byte> Bytes, FSpatialProgramLease& Out) noexcept;
	[[nodiscard]] FSpatialProgramDefinition GetDefinition() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept;

private:
	struct FStorage;
	RuntimeSupport::TUnique<FStorage> Storage;
};
}
