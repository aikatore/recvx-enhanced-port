// BioRand key routing, internal: the sets the route finder and solver keep (C#: ImmutableHashSet, MultiSet).
// Sorted vectors: iteration is always in a fixed order (never hash order), and copying a state, which the C#
// immutable collections make cheap, is one memcpy-like copy per set.
#pragma once

#include "graph.h"

#include <algorithm>
#include <functional>
#include <map>
#include <vector>

namespace biorand::routing
{
    template <typename T, typename Less = std::less<T>>
    class SortedSet
    {
    public:
        bool Contains(const T& x) const
        {
            auto it = std::lower_bound(_items.begin(), _items.end(), x, Less());
            return it != _items.end() && !Less()(x, *it);
        }
        bool Add(const T& x)
        {
            auto it = std::lower_bound(_items.begin(), _items.end(), x, Less());
            if (it != _items.end() && !Less()(x, *it))
                return false;
            _items.insert(it, x);
            return true;
        }
        bool Remove(const T& x)
        {
            auto it = std::lower_bound(_items.begin(), _items.end(), x, Less());
            if (it == _items.end() || Less()(x, *it))
                return false;
            _items.erase(it);
            return true;
        }
        void UnionWith(const SortedSet& other)
        {
            std::vector<T> merged;
            merged.reserve(_items.size() + other._items.size());
            std::set_union(_items.begin(), _items.end(), other._items.begin(), other._items.end(),
                           std::back_inserter(merged), Less());
            _items.swap(merged);
        }
        int Count() const { return (int)_items.size(); }
        bool Empty() const { return _items.empty(); }
        typename std::vector<T>::const_iterator begin() const { return _items.begin(); }
        typename std::vector<T>::const_iterator end() const { return _items.end(); }

    private:
        std::vector<T> _items;
    };

    using NodeSet = SortedSet<int>;                    // node ids
    using EdgeSet = SortedSet<const Edge*, EdgeLess>;  // edges of one graph, in edge order

    // Collections/MultiSet.cs ImmutableMultiSet<Key>: key id -> count (> 0).
    class KeyBag
    {
    public:
        int GetCount(int key) const
        {
            auto it = _counts.find(key);
            return it == _counts.end() ? 0 : it->second;
        }
        void Add(int key) { _counts[key]++; }
        void AddRange(const KeyBag& other)
        {
            for (const auto& kv : other._counts)
                _counts[kv.first] += kv.second;
        }
        // Removes one copy; nothing if there is none.
        void Remove(int key)
        {
            auto it = _counts.find(key);
            if (it != _counts.end() && --it->second == 0)
                _counts.erase(it);
        }
        const std::map<int, int>& Counts() const { return _counts; }

    private:
        std::map<int, int> _counts;
    };

    // Distinct keys in first-occurrence order with their counts (C# edge.RequiredKeys.GroupBy(x => x)).
    inline std::vector<std::pair<const Key*, int>> GroupKeys(const std::vector<Key>& keys)
    {
        std::vector<std::pair<const Key*, int>> groups;
        for (const auto& k : keys)
        {
            auto it = std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return *g.first == k; });
            if (it == groups.end())
                groups.emplace_back(&k, 1);
            else
                it->second++;
        }
        return groups;
    }
}
