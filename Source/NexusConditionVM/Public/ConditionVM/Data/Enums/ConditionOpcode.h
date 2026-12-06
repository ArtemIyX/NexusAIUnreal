#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
enum class EConditionOpcode : std::uint8_t
{
	Invalid = 0x00,
	PushBool = 0x01,
	PushInt32 = 0x02,
	PushFloat32 = 0x03,
	LoadAgentBool = 0x10,
	LoadAgentInt32 = 0x11,
	LoadAgentFloat32 = 0x12,
	LoadSquadBool = 0x13,
	LoadSquadInt32 = 0x14,
	LoadSquadFloat32 = 0x15,
	CompareLess = 0x20,
	CompareLessEqual = 0x21,
	CompareGreater = 0x22,
	CompareGreaterEqual = 0x23,
	CompareEqual = 0x24,
	CompareNotEqual = 0x25,
	Add = 0x28,
	Subtract = 0x29,
	Multiply = 0x2A,
	Divide = 0x2B,
	Min = 0x2C,
	Max = 0x2D,
	Abs = 0x2E,
	Clamp01 = 0x2F,
	And = 0x30,
	Or = 0x31,
	Not = 0x32,
	EventSet = 0x33,
	Jump = 0x40,
	JumpIfFalse = 0x41,
	JumpIfTrue = 0x42,
	Return = 0x7F,
};
}
