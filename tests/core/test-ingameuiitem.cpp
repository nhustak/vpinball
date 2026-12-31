// license:GPLv3+

// Settings menu items built from a property id. nh.32 crashed when Settings > Frontend Settings was opened (or rebuilt when the
// Home Screen Style changed): the "Warn Before Starting a Broken Table" item passed a bool getter with a two-argument setter, which
// silently picked the enum overload, so the item looked the bool property up as an enum, got nullptr and copied from it.
// These tests pin both guards: the mismatched call no longer compiles, and a mismatched lookup becomes an inert placeholder.

#include "core/stdafx.h"
#include "../vpx-test.h"

#include "ui/live/ingameui/InGameUIItem.h"

#include "doctest.h"

#include <type_traits>

using namespace VPX::InGameUI;
using VPX::Properties::PropertyRegistry;

namespace
{
struct BoolGetter
{
   bool operator()() const { return true; }
};
struct IntGetter
{
   int operator()() const { return 1; }
};
struct TwoArgBoolSetter
{
   void operator()(bool, bool) const { }
};
struct OneArgBoolSetter
{
   void operator()(bool) const { }
};
struct TwoArgIntSetter
{
   void operator()(int, int) const { }
};

using PropId = PropertyRegistry::PropId;

// The exact nh.32 mistake: bool getter + (bool, bool) setter must be rejected at compile time.
static_assert(!std::is_constructible_v<InGameUIItem, PropId, BoolGetter, TwoArgBoolSetter>);
// A bool getter with an (int, int) setter is the same mistake.
static_assert(!std::is_constructible_v<InGameUIItem, PropId, BoolGetter, TwoArgIntSetter>);
// The correct forms still compile.
static_assert(std::is_constructible_v<InGameUIItem, PropId, BoolGetter, OneArgBoolSetter>);
static_assert(std::is_constructible_v<InGameUIItem, PropId, IntGetter, TwoArgIntSetter>);
static_assert(std::is_constructible_v<InGameUIItem, PropId, std::function<int()>, std::function<void(int, int)>>);

const string& RegisteredLabel(const PropId propId) { return Settings::GetRegistry().GetProperty(propId)->m_label; }

bool IsPlaceholder(const InGameUIItem& item) { return item.m_label.ends_with(" (unavailable)"s); }
}

TEST_CASE("InGameUIItem from a property id")
{
   const PropId boolProp = Settings::m_propFrontend_AuditBeforeLaunch;
   const PropId enumProp = Settings::m_propFrontend_HomeStyle;
   REQUIRE(Settings::GetRegistry().GetBoolProperty(boolProp) != nullptr);
   REQUIRE(Settings::GetRegistry().GetEnumProperty(enumProp) != nullptr);

   SUBCASE("enum item on a bool property (the nh.32 crash) becomes an inert placeholder")
   {
      int changes = 0;
      const InGameUIItem item(boolProp, std::function<int()>([]() { return 1; }), std::function<void(int, int)>([&changes](int, int) { ++changes; }));
      CHECK(item.m_type == InGameUIItem::Type::Property);
      CHECK(IsPlaceholder(item));
      CHECK(item.m_label.starts_with(RegisteredLabel(boolProp)));
      CHECK(item.GetIntValue() == 0);
      item.SetValue(1);
      CHECK(changes == 0);
   }

   SUBCASE("enum item on an enum property keeps the registered label and forwards changes")
   {
      int value = 0;
      int changes = 0;
      const InGameUIItem item(enumProp, std::function<int()>([&value]() { return value; }), std::function<void(int, int)>([&](int, int v) { value = v; ++changes; }));
      CHECK_FALSE(IsPlaceholder(item));
      CHECK(item.m_label == RegisteredLabel(enumProp));
      item.SetValue(1);
      CHECK(changes == 1);
      CHECK(value == 1);
      CHECK(item.GetIntValue() == 1);
   }

   SUBCASE("bool item on a bool property works (the fixed Frontend Settings call)")
   {
      bool value = true;
      int changes = 0;
      const InGameUIItem item(boolProp, [&value]() { return value; }, [&](bool v) { value = v; ++changes; });
      CHECK_FALSE(IsPlaceholder(item));
      CHECK(item.m_label == RegisteredLabel(boolProp));
      item.SetValue(false);
      CHECK(changes == 1);
      CHECK_FALSE(value);
   }

   SUBCASE("bool item on an enum property becomes a placeholder and never calls the setter")
   {
      int changes = 0;
      const InGameUIItem item(enumProp, std::function<bool()>([]() { return false; }), std::function<void(bool)>([&changes](bool) { ++changes; }));
      CHECK(IsPlaceholder(item));
      item.SetValue(true);
      CHECK(changes == 0);
   }

   SUBCASE("int item on a bool property becomes a placeholder")
   {
      int changes = 0;
      const InGameUIItem item(boolProp, "%d"s, []() { return 5; }, [&changes](int, int) { ++changes; });
      CHECK(IsPlaceholder(item));
      CHECK(item.GetIntValue() == 0);
      item.SetValue(3);
      CHECK(changes == 0);
   }

   SUBCASE("float item on a bool property becomes a placeholder")
   {
      int changes = 0;
      const InGameUIItem item(boolProp, 1.f, "%.1f"s, []() { return 2.f; }, [&changes](float, float) { ++changes; });
      CHECK(IsPlaceholder(item));
      CHECK(item.GetFloatValue() == 0.f);
      item.SetValue(1.f);
      CHECK(changes == 0);
   }

   SUBCASE("string item on a bool property becomes a placeholder")
   {
      int changes = 0;
      const InGameUIItem item(boolProp, []() { return "x"s; }, [&changes](const string&, const string&) { ++changes; });
      CHECK(IsPlaceholder(item));
      item.SetValue("y"s);
      CHECK(changes == 0);
   }

   SUBCASE("an id that was never registered becomes a placeholder")
   {
      const PropId unknown { PropertyRegistry::StoreType::String, 0xFFFF };
      REQUIRE(Settings::GetRegistry().GetProperty(unknown) == nullptr);
      int changes = 0;
      const InGameUIItem item(unknown, []() { return "x"s; }, [&changes](const string&, const string&) { ++changes; });
      CHECK(item.m_label == "Unknown setting (unavailable)"s);
      item.SetValue("y"s);
      CHECK(changes == 0);
   }
}
