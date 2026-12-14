#pragma once

namespace Nexus::Attention
{
// Unit vector in a right-handed coordinate system (Z up, +Y left for +X forward).
// A host with +Y right converts both heading and sensory directions at the adapter boundary.
struct FAttentionDirection
{
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
};
}
