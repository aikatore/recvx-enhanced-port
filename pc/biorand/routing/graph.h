// BioRand key routing: the graph (C++ port of IntelOrca.Biohazard.BioRand.Common/Routing, biorand/common main
// 72cbfc2 with fix-softlock-routes a66445d merged; MIT, Copyright (c) 2024 Ted John, see LICENSE here).
//
// A standalone library: nothing here knows the game. Input is a generic graph of rooms, item slots, edges and keys
// plus a 64-bit seed; output is which key goes in which item slot (route.h). Names and order follow the C# files so
// the two read side by side; each section names its C# file.
//
// C# reference types (Graph, Route) are shared_ptr / values here; C# structs (Key, Node, Edge, Requirement) are
// values. Ids are the identity, as in C#: equality and order of keys, nodes and edges go by id only.
//
// Not ported (not needed to route; debugging or I/O in C#): Graph.Subgraphs, ToMermaid, Serialize, FromJson
// (tests/json.h has a reader for the test data), ValidateNoReturns (commented out in C#), Requirement.IsSoft (only
// the serialiser and the guaranteed-requirements code before 310937c used it).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace biorand::routing
{
    // ---- KeyKind.cs (the C# spelling "Reusuable" kept)
    enum class KeyKind
    {
        Reusuable,    // used any number of times
        Consumable,   // used up by the door that takes it
        Removable     // used, and picked up again (CVX: the Eagle Plate)
    };

    // ---- NodeKind.cs
    enum class NodeKind : uint8_t
    {
        Default,   // a room (or any other gate)
        Item       // an item slot: a key can be placed in it
    };

    // ---- Key.cs
    struct Key
    {
        int Id = 0;
        int Group = 0;   // bit mask: the key fits an item slot whose group has all these bits
        KeyKind Kind = KeyKind::Reusuable;
        std::string Label;

        Key() = default;
        Key(int id, int group, KeyKind kind, std::string label)
            : Id(id), Group(group), Kind(kind), Label(std::move(label)) {}

        bool IsDefault() const { return Id == 0; }
        std::string ToString() const { return "#" + std::to_string(Id) + " (" + Label + ")"; }
    };
    inline bool operator==(const Key& a, const Key& b) { return a.Id == b.Id; }
    inline bool operator!=(const Key& a, const Key& b) { return a.Id != b.Id; }
    inline bool operator<(const Key& a, const Key& b) { return a.Id < b.Id; }

    // ---- Node.cs
    struct Node
    {
        int Id = 0;
        int Group = 0;   // item slots: which keys fit (Key.Group)
        NodeKind Kind = NodeKind::Default;
        std::string Label;

        Node() = default;
        Node(int id, int group, NodeKind kind, std::string label)
            : Id(id), Group(group), Kind(kind), Label(std::move(label)) {}

        bool IsDefault() const { return Id == 0; }
        bool IsItem() const { return Kind == NodeKind::Item; }
        std::string ToString() const { return "#" + std::to_string(Id) + " (" + Label + ")"; }
    };
    inline bool operator==(const Node& a, const Node& b) { return a.Id == b.Id; }
    inline bool operator!=(const Node& a, const Node& b) { return a.Id != b.Id; }
    inline bool operator<(const Node& a, const Node& b) { return a.Id < b.Id; }

    // The stable name of a key or node for the random streams (rng.h): its label, or "#id" without one. Give every
    // node and key a unique label and adding or renumbering others changes none of their decisions; equal labels
    // draw equal random keys and fall back to the id order.
    inline std::string StableName(const Key& k) { return k.Label.empty() ? "#" + std::to_string(k.Id) : k.Label; }
    inline std::string StableName(const Node& n) { return n.Label.empty() ? "#" + std::to_string(n.Id) : n.Label; }

    // ---- GraphException.cs
    class GraphException : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    // ---- Requirement.cs: a key, or a room that must have been visited
    class Requirement
    {
    public:
        Requirement(const Key& key) : _isKey(true), _key(key)
        {
            if (key.IsDefault())
                throw std::invalid_argument("Key is uninitialized");
        }
        Requirement(const Node& node) : _isKey(false), _node(node)
        {
            if (node.IsDefault())
                throw std::invalid_argument("Node is uninitialized");
        }

        int Id() const { return _isKey ? _key.Id : _node.Id; }
        const std::string& Label() const { return _isKey ? _key.Label : _node.Label; }
        bool IsKey() const { return _isKey; }
        bool IsNode() const { return !_isKey; }
        const Key& AsKey() const { return _key; }     // C# Requirement.Key (valid if IsKey)
        const Node& AsNode() const { return _node; }  // C# Requirement.Node (valid if IsNode)
        std::string ToString() const { return _isKey ? _key.ToString() : _node.ToString(); }

        friend bool operator==(const Requirement& a, const Requirement& b) { return a._isKey == b._isKey && a.Id() == b.Id(); }
        friend bool operator!=(const Requirement& a, const Requirement& b) { return !(a == b); }

    private:
        bool _isKey;
        Key _key;
        Node _node;
    };

    // ---- Edge.cs
    enum class EdgeKind
    {
        // Either way. Requirements can be met from either side; once unlocked it stays open both ways
        // (a door that takes a key, usable from either side).
        TwoWay,
        // Either way once unlocked, but it unlocks only from the source side (a chained door: the bolt cutter is
        // used from one side, then the door is two way).
        UnlockTwoWay,
        // Only ever source to destination, but the player can get back to the source side some other way
        // (a ladder that breaks, a chute).
        OneWay,
        // Through once, never back (the lift / cable car to the lab).
        NoReturn,
    };

    struct Edge
    {
        Node Source;
        Node Destination;
        std::vector<Requirement> Requires;
        EdgeKind Kind = EdgeKind::TwoWay;
        // C# computes these on each use (LINQ over Requires); the same values, kept.
        std::vector<Key> RequiredKeys;
        std::vector<Node> RequiredNodes;

        Edge(Node source, Node destination, std::vector<Requirement> reqs, EdgeKind kind);

        // Edges are ordered by source id, then destination id (C# Edge.CompareTo). A graph has at most one edge
        // per pair (GraphBuilder.Edge), so this is a total order.
        int CompareTo(const Edge& other) const
        {
            if (Source.Id != other.Source.Id)
                return Source.Id < other.Source.Id ? -1 : 1;
            return Destination.Id < other.Destination.Id ? -1 : Destination.Id > other.Destination.Id ? 1 : 0;
        }
        bool Contains(const Node& n) const { return Source == n || Destination == n; }
        const Node& Inverse(const Node& n) const;
        std::string ToString() const;
    };

    // The order of edge pointers inside the route finder's sets (sorted, never hash-ordered).
    struct EdgeLess
    {
        bool operator()(const Edge* a, const Edge* b) const { return a->CompareTo(*b) < 0; }
    };

    class Graph;
    class Route;
    struct RouteFinderOptions;
    using GraphPtr = std::shared_ptr<const Graph>;

    // ---- Graph.cs. Built once, never changed: pointers to its edges stay valid as long as it lives.
    class Graph : public std::enable_shared_from_this<Graph>
    {
    public:
        std::vector<Key> Keys;
        std::vector<Node> Nodes;   // Nodes[0] is the start
        std::vector<Edge> Edges;
        Node Start;

        Graph(std::vector<Key> keys, std::vector<Node> nodes, std::vector<Edge> edges);
        Graph(const Graph&) = delete;
        Graph& operator=(const Graph&) = delete;

        // Each sorted by edge order (C# EdgeMap / InverseEdgeMap).
        const std::vector<const Edge*>& GetEdgesFrom(const Node& node) const;
        const std::vector<const Edge*>& GetEdgesTo(const Node& node) const;
        std::vector<const Edge*> GetEdges(const Node& node) const;
        // Edges the player can leave the node by: its own, and two-way edges into it.
        std::vector<const Edge*> GetApplicableEdgesFrom(const Node& node) const;
        // Edges the player can reach the node by: two-way edges out of it, and all into it.
        std::vector<const Edge*> GetApplicableEdgesTo(const Node& node) const;

        // Lookup by id (not in C#, where a Key/Node value carries everything; the route keeps ids).
        const routing::Key& GetKey(int id) const;
        const routing::Node& GetNode(int id) const;

        routing::Route GenerateRoute(uint64_t seed, const RouteFinderOptions& options) const;
        routing::Route GenerateRoute(uint64_t seed = 0) const;

    private:
        std::map<int, std::vector<const Edge*>> _edgeMap;
        std::map<int, std::vector<const Edge*>> _inverseEdgeMap;
        std::map<int, size_t> _keyIndex;
        std::map<int, size_t> _nodeIndex;
    };

    // ---- GraphBuilder.cs: builds a graph to randomise the location of key items. Ids count up from 1 over keys,
    // rooms and items alike, in creation order.
    class GraphBuilder
    {
    public:
        routing::Key Key(KeyKind kind) { return Key(std::string(), 0, kind); }
        routing::Key Key(std::string label = {}, int group = 0, KeyKind kind = KeyKind::Reusuable);

        routing::Node Room(std::string label = {});

        routing::Node Item(const routing::Node& room) { return Item(std::string(), 0, room); }
        template <typename... R>
        routing::Node Item(std::string label, const routing::Node& room, const R&... reqs)
        {
            return Item(std::move(label), 0, room, {Requirement(reqs)...});
        }
        template <typename... R>
        routing::Node Item(std::string label, int group, const routing::Node& room, const R&... reqs)
        {
            return Item(std::move(label), group, room, {Requirement(reqs)...});
        }
        // An item slot in the room (and the two-way edge to it, which the requirements gate).
        routing::Node Item(std::string label, int group, const routing::Node& room, std::vector<Requirement> reqs);

        // Adds the edge, or returns the existing one between the two nodes (throws on a conflicting one).
        routing::Edge Edge(const routing::Node& sourceRoom, const routing::Node& targetRoom, EdgeKind kind,
                           std::vector<Requirement> reqs);

        template <typename... R>
        routing::Edge Door(const routing::Node& s, const routing::Node& t, const R&... reqs)
        {
            return Edge(s, t, EdgeKind::TwoWay, {Requirement(reqs)...});
        }
        template <typename... R>
        routing::Edge BlockedDoor(const routing::Node& s, const routing::Node& t, const R&... reqs)
        {
            return Edge(s, t, EdgeKind::UnlockTwoWay, {Requirement(reqs)...});
        }
        template <typename... R>
        routing::Edge OneWay(const routing::Node& s, const routing::Node& t, const R&... reqs)
        {
            return Edge(s, t, EdgeKind::OneWay, {Requirement(reqs)...});
        }
        template <typename... R>
        routing::Edge NoReturn(const routing::Node& s, const routing::Node& t, const R&... reqs)
        {
            return Edge(s, t, EdgeKind::NoReturn, {Requirement(reqs)...});
        }

        GraphPtr ToGraph() const;
        routing::Route GenerateRoute(uint64_t seed = 0) const;

    private:
        int GetNextId() { return ++_id; }

        std::vector<routing::Key> _keys;
        std::vector<routing::Node> _nodes;
        std::vector<routing::Edge> _edges;
        int _id = 0;
    };

    // ---- DependencyGraphBuilder.cs: builds a graph by passing the requirements (dependencies) when creating
    // each node.
    class DependencyGraphBuilder
    {
    public:
        routing::Key ReusuableKey(int group, std::string label) { return _graphBuilder.Key(std::move(label), group); }
        routing::Key ConsumableKey(int group, std::string label) { return _graphBuilder.Key(std::move(label), group, KeyKind::Consumable); }
        routing::Key RemovableKey(int group, std::string label) { return _graphBuilder.Key(std::move(label), group, KeyKind::Removable); }

        template <typename... R>
        routing::Node Item(int group, std::string label, const routing::Node& source, const R&... reqs)
        {
            return _graphBuilder.Item(std::move(label), group, source, reqs...);
        }

        routing::Node AndGate(std::string label) { return _graphBuilder.Room(std::move(label)); }
        template <typename... R>
        routing::Node AndGate(std::string label, const routing::Node& source, const R&... reqs)
        {
            auto node = _graphBuilder.Room(std::move(label));
            _graphBuilder.Door(source, node, reqs...);
            return node;
        }

        template <typename... N>
        routing::Node OrGate(std::string label, const N&... sources)
        {
            auto node = _graphBuilder.Room(std::move(label));
            (_graphBuilder.Door(sources, node), ...);
            return node;
        }

        template <typename... R>
        routing::Node OneWay(std::string label, const routing::Node& source, const R&... reqs)
        {
            auto node = _graphBuilder.Room(std::move(label));
            _graphBuilder.OneWay(source, node, reqs...);
            return node;
        }

        template <typename... R>
        routing::Node NoReturn(std::string label, const routing::Node& source, const R&... reqs)
        {
            auto node = _graphBuilder.Room(std::move(label));
            _graphBuilder.NoReturn(source, node, reqs...);
            return node;
        }

        GraphPtr Build() const { return _graphBuilder.ToGraph(); }
        routing::Route GenerateRoute(uint64_t seed = 0) const;

    private:
        GraphBuilder _graphBuilder;
    };
}
