// BioRand key routing: Edge.cs, Graph.cs, GraphBuilder.cs, DependencyGraphBuilder.cs (see graph.h).
#include "graph.h"
#include "route.h"

#include <algorithm>

namespace biorand::routing
{
    // ---- Edge.cs
    Edge::Edge(Node source, Node destination, std::vector<Requirement> reqs, EdgeKind kind)
        : Source(std::move(source)), Destination(std::move(destination)), Requires(std::move(reqs)), Kind(kind)
    {
        for (const auto& r : Requires)
        {
            if (r.IsKey())
                RequiredKeys.push_back(r.AsKey());
            else
                RequiredNodes.push_back(r.AsNode());
        }
    }

    const Node& Edge::Inverse(const Node& n) const
    {
        if (Source == n)
            return Destination;
        if (Destination == n)
            return Source;
        throw std::invalid_argument("Edge does not contain given node");
    }

    std::string Edge::ToString() const
    {
        std::string reqText;
        if (!Requires.empty())
        {
            reqText = " [";
            for (size_t i = 0; i < Requires.size(); i++)
                reqText += (i ? ", " : "") + Requires[i].ToString();
            reqText += "] ";
        }
        switch (Kind)
        {
        case EdgeKind::TwoWay: return Source.ToString() + " <=" + reqText + "=> " + Destination.ToString();
        case EdgeKind::UnlockTwoWay: return Source.ToString() + " ==" + reqText + "=> " + Destination.ToString();
        case EdgeKind::OneWay: return Source.ToString() + " --" + reqText + "-> " + Destination.ToString();
        case EdgeKind::NoReturn: return Source.ToString() + " | " + reqText + " |> " + Destination.ToString();
        }
        throw std::logic_error("unknown EdgeKind");
    }

    // ---- Graph.cs
    Graph::Graph(std::vector<Key> keys, std::vector<Node> nodes, std::vector<Edge> edges)
        : Keys(std::move(keys)), Nodes(std::move(nodes)), Edges(std::move(edges))
    {
        if (Nodes.empty())
            throw std::invalid_argument("Graph contains no nodes");

        for (const auto& e : Edges)
        {
            _edgeMap[e.Source.Id].push_back(&e);
            _inverseEdgeMap[e.Destination.Id].push_back(&e);
        }
        for (auto* map : {&_edgeMap, &_inverseEdgeMap})
            for (auto& kv : *map)
                std::sort(kv.second.begin(), kv.second.end(), EdgeLess());
        for (size_t i = 0; i < Keys.size(); i++)
            _keyIndex[Keys[i].Id] = i;
        for (size_t i = 0; i < Nodes.size(); i++)
            _nodeIndex[Nodes[i].Id] = i;
        Start = Nodes.front();
    }

    static const std::vector<const Edge*> s_noEdges;

    const std::vector<const Edge*>& Graph::GetEdgesFrom(const Node& node) const
    {
        auto it = _edgeMap.find(node.Id);
        return it == _edgeMap.end() ? s_noEdges : it->second;
    }

    const std::vector<const Edge*>& Graph::GetEdgesTo(const Node& node) const
    {
        auto it = _inverseEdgeMap.find(node.Id);
        return it == _inverseEdgeMap.end() ? s_noEdges : it->second;
    }

    std::vector<const Edge*> Graph::GetEdges(const Node& node) const
    {
        auto result = GetEdgesFrom(node);
        const auto& to = GetEdgesTo(node);
        result.insert(result.end(), to.begin(), to.end());
        return result;
    }

    std::vector<const Edge*> Graph::GetApplicableEdgesFrom(const Node& node) const
    {
        auto result = GetEdgesFrom(node);
        for (const Edge* e : GetEdgesTo(node))
            if (e->Kind == EdgeKind::TwoWay)
                result.push_back(e);
        return result;
    }

    std::vector<const Edge*> Graph::GetApplicableEdgesTo(const Node& node) const
    {
        std::vector<const Edge*> result;
        for (const Edge* e : GetEdgesFrom(node))
            if (e->Kind == EdgeKind::TwoWay)
                result.push_back(e);
        const auto& to = GetEdgesTo(node);
        result.insert(result.end(), to.begin(), to.end());
        return result;
    }

    const Key& Graph::GetKey(int id) const
    {
        auto it = _keyIndex.find(id);
        if (it == _keyIndex.end())
            throw std::out_of_range("no key #" + std::to_string(id));
        return Keys[it->second];
    }

    const Node& Graph::GetNode(int id) const
    {
        auto it = _nodeIndex.find(id);
        if (it == _nodeIndex.end())
            throw std::out_of_range("no node #" + std::to_string(id));
        return Nodes[it->second];
    }

    Route Graph::GenerateRoute(uint64_t seed, const RouteFinderOptions& options) const
    {
        return RouteFinder(seed, options).Find(shared_from_this());
    }

    Route Graph::GenerateRoute(uint64_t seed) const
    {
        return GenerateRoute(seed, RouteFinderOptions());
    }

    // ---- GraphBuilder.cs
    Key GraphBuilder::Key(std::string label, int group, KeyKind kind)
    {
        routing::Key key(GetNextId(), group, kind, std::move(label));
        _keys.push_back(key);
        return key;
    }

    Node GraphBuilder::Room(std::string label)
    {
        routing::Node node(GetNextId(), 0, NodeKind::Default, std::move(label));
        _nodes.push_back(node);
        return node;
    }

    Node GraphBuilder::Item(std::string label, int group, const routing::Node& room, std::vector<Requirement> reqs)
    {
        routing::Node item(GetNextId(), group, NodeKind::Item, std::move(label));
        _nodes.push_back(item);
        Edge(room, item, EdgeKind::TwoWay, std::move(reqs));
        return item;
    }

    // The C# branch conditions are kept as they are (including their asymmetric ||s): they decide which graphs
    // are accepted and which edge wins.
    Edge GraphBuilder::Edge(const routing::Node& sourceRoom, const routing::Node& targetRoom, EdgeKind kind,
                            std::vector<Requirement> reqs)
    {
        if (sourceRoom.IsDefault())
            throw std::invalid_argument("Source node is uninitialized");
        if (targetRoom.IsDefault())
            throw std::invalid_argument("Target node is uninitialized");

        auto find = [&](const routing::Node& s, const routing::Node& t) -> int {
            for (size_t i = 0; i < _edges.size(); i++)
                if (_edges[i].Source == s && _edges[i].Destination == t)
                    return (int)i;
            return -1;
        };

        int index = find(sourceRoom, targetRoom);
        if (index != -1)
        {
            const auto& existingEdge = _edges[index];
            if (existingEdge.Kind != kind)
                throw GraphException("Duplicate edge added with different kind");
            if (existingEdge.Requires != reqs)
                throw GraphException("Duplicate edge added with different requirements");
            return existingEdge;
        }
        index = find(targetRoom, sourceRoom);
        if (index != -1)
        {
            const auto& existingEdge = _edges[index];
            if (existingEdge.Kind == EdgeKind::TwoWay && kind == EdgeKind::TwoWay)
            {
                if (existingEdge.Requires == reqs)
                    return existingEdge;
                if (!existingEdge.Requires.empty())
                {
                    if (!reqs.empty())
                        throw GraphException("Duplicate inverse edge added with different requirements");
                    return existingEdge;
                }
                // Allow replacement of 0 requirements
            }
            else if (existingEdge.Kind == EdgeKind::NoReturn || kind == EdgeKind::NoReturn)
            {
                throw GraphException("Duplicate inverse edge added, one of which is set to NoReturn");
            }
            else if (existingEdge.Kind == EdgeKind::OneWay || kind == EdgeKind::OneWay)
            {
                throw GraphException("Duplicate inverse edge added, one of which is set to OneWay");
            }
            else if (existingEdge.Kind == EdgeKind::TwoWay || kind == EdgeKind::UnlockTwoWay)
            {
                if (!existingEdge.Requires.empty())
                    throw GraphException("Duplicate inverse edge found with requirements when adding unblock");
            }
            else if (existingEdge.Kind == EdgeKind::UnlockTwoWay || kind == EdgeKind::TwoWay)
            {
                if (!reqs.empty())
                    throw GraphException("Duplicate inverse unblock edge found when this side has requirements");
                return _edges[index];
            }
            else
            {
                throw std::logic_error("not implemented");
            }
        }

        routing::Edge edge(sourceRoom, targetRoom, std::move(reqs), kind);
        if (index != -1)
            _edges[index] = edge;
        else
            _edges.push_back(edge);
        return edge;
    }

    GraphPtr GraphBuilder::ToGraph() const
    {
        return std::make_shared<const Graph>(_keys, _nodes, _edges);
    }

    Route GraphBuilder::GenerateRoute(uint64_t seed) const
    {
        return RouteFinder(seed).Find(ToGraph());
    }

    // ---- DependencyGraphBuilder.cs
    Route DependencyGraphBuilder::GenerateRoute(uint64_t seed) const
    {
        return RouteFinder(seed).Find(Build());
    }
}
