// A minimal test runner for the routing tests (no test framework: the library has no dependencies, nor do its
// tests). TEST(name) registers a case; Assert* throw, which fails the case and moves on to the next.
#pragma once

#include "route.h"

#include <algorithm>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace biorand::routing::test
{
    struct Case
    {
        std::string Name;
        std::function<void()> Run;
    };

    inline std::vector<Case>& Cases()
    {
        static std::vector<Case> cases;
        return cases;
    }

    struct Register
    {
        Register(const char* name, std::function<void()> run) { Cases().push_back({name, std::move(run)}); }
    };

    struct Failure : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    inline void Fail(const std::string& message, const char* file, int line)
    {
        std::ostringstream s;
        s << file << ":" << line << ": " << message;
        throw Failure(s.str());
    }

    // C# tests loop over this many seeds (TestRouting.Retries).
    constexpr int Retries = 100;

    inline std::string Str(const std::optional<Key>& k) { return k ? k->ToString() : "(null)"; }

    // TestRouting.cs's assertion helpers.
    inline void AssertItemNotFulfilled(const Route& route, const Node& item)
    {
        auto actual = route.GetItemContents(item);
        if (actual)
            Fail("Expected " + item.ToString() + " to be unfulfilled but was " + Str(actual), __FILE__, __LINE__);
    }

    inline void AssertItem(const Route& route, const Node& item, std::initializer_list<std::optional<Key>> expected)
    {
        auto actual = route.GetItemContents(item);
        for (const auto& e : expected)
        {
            if (e.has_value() == actual.has_value() && (!e || *e == *actual))
                return;
        }
        std::string list;
        for (const auto& e : expected)
            list += (list.empty() ? "" : ", ") + Str(e);
        Fail("Expected " + item.ToString() + " to be {" + list + "} but was " + Str(actual), __FILE__, __LINE__);
    }

    inline void AssertKeyOnce(const Route& route, const Key& key, std::initializer_list<Node> expected)
    {
        std::vector<Node> items;
        for (const auto& x : route.Graph->Nodes)
        {
            auto k = route.GetItemContents(x);
            if (x.Kind == NodeKind::Item && k && *k == key)
                items.push_back(x);
        }
        std::string list;
        for (const auto& e : expected)
            list += (list.empty() ? "" : ", ") + e.ToString();
        if (items.empty())
            Fail("Expected " + key.ToString() + " to be at {" + list + "} but was not placed", __FILE__, __LINE__);
        for (const auto& item : items)
        {
            if (std::find(expected.begin(), expected.end(), item) == expected.end())
                Fail("Expected " + key.ToString() + " to be at {" + list + "} but was at " + item.ToString(), __FILE__, __LINE__);
        }
        if (items.size() != 1)
            Fail("Expected key to only be placed once: " + key.ToString(), __FILE__, __LINE__);
    }

    inline void AssertKeyQuantity(const Route& route, const Key& key, int expectedCount)
    {
        int actualCount = (int)route.GetItemsContainingKey(key).size();
        if (actualCount != expectedCount)
            Fail("Expected " + key.ToString() + " placed " + std::to_string(expectedCount) + " times, was " +
                 std::to_string(actualCount), __FILE__, __LINE__);
    }
}

#define TEST(name)                                                                                   \
    static void test_##name();                                                                       \
    static biorand::routing::test::Register register_##name(#name, test_##name);                     \
    static void test_##name()

#define ASSERT_TRUE(cond, msg)                                                                       \
    do                                                                                               \
    {                                                                                                \
        if (!(cond))                                                                                 \
            biorand::routing::test::Fail(std::string("assert failed: " #cond " ") + (msg), __FILE__, __LINE__); \
    } while (0)

#define ASSERT_EQ(expected, actual, msg)                                                             \
    do                                                                                               \
    {                                                                                                \
        auto e_ = (expected);                                                                        \
        auto a_ = (actual);                                                                          \
        if (!(e_ == a_))                                                                             \
        {                                                                                            \
            std::ostringstream s_;                                                                   \
            s_ << "expected " #expected " == " #actual " (" << (long long)e_ << " vs " << (long long)a_ << ") " << (msg); \
            biorand::routing::test::Fail(s_.str(), __FILE__, __LINE__);                             \
        }                                                                                            \
    } while (0)
