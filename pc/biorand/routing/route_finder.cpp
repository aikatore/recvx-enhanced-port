// BioRand key routing: RouteFinder.cs and DeadEndInfo.cs (see route.h). Function for function in the C# order.
#include "route.h"
#include "rng.h"
#include "sorted_set.h"

#include <algorithm>
#include <deque>

namespace biorand::routing
{
    namespace
    {
        // C# State.Log is an ImmutableList<string>; a shared tail list here, so copying a state does not copy it.
        struct LogEntry
        {
            std::string Text;
            std::shared_ptr<const LogEntry> Prev;
        };
    }

    // ---- RouteFinder.State. A value: every "new State(this)" of the C# is a copy; Parent is shared.
    class RouteFinder::State
    {
    public:
        const Graph* Input = nullptr;
        std::shared_ptr<const State> Parent;
        EdgeSet Next;
        EdgeSet OneWay;
        NodeSet SpareItems;
        NodeSet Visited;
        // Rooms the player must have been through before this subgraph began. They count towards edge
        // requirements but are not visited here, so a way back into one is still followed.
        NodeSet Guaranteed;
        EdgeSet Crossed;
        KeyBag Keys;
        OneToManyDictionary ItemToKey;
        std::shared_ptr<const LogEntry> Log;

        explicit State(const Graph* input) : Input(input) {}

        State Clear(const std::vector<int>& guaranteed, const std::vector<int>& keys) const
        {
            State result = *this;
            result.Reset(guaranteed, keys);
            return result;
        }

        State Fork(const std::vector<int>& guaranteed, const std::vector<int>& keys) const
        {
            State result = *this;
            result.Parent = std::make_shared<const State>(*this);
            result.Reset(guaranteed, keys);
            return result;
        }

        State Cross(const Edge* edge) const
        {
            State result = *this;
            result.Crossed.Add(edge);
            return result;
        }

        State RemoveOneWay(const Edge* edge) const
        {
            State result = *this;
            result.OneWay.Remove(edge);
            return result;
        }

        State AddOneWay(const Edge* edge) const
        {
            State result = *this;
            result.OneWay.Add(edge);
            return result;
        }

        State VisitNode(const Node& node) const
        {
            // Can we join
            for (const State* parent = Parent.get(); parent; parent = parent->Parent.get())
            {
                if (parent->Visited.Contains(node.Id))
                    return Join(parent);
            }

            State result = *this;
            result.Visited.Add(node.Id);
            if (node.Kind == NodeKind::Item)
            {
                int key;
                if (ItemToKey.TryGetValue(node.Id, key))
                    result.Keys.Add(key);
                else
                    result.SpareItems.Add(node.Id);
            }

            for (const Edge* e : Input->GetApplicableEdgesFrom(node))
                if (!result.IsEdgeVisited(*e))
                    result.Next.Add(e);
            result.AppendLog("Visit node: " + node.ToString());
            return result;
        }

        // Whether any edge is left to open. A door back into a room passed before this subgraph began is not:
        // that room was dealt with where it was visited. Nor is one into a room already reached another way,
        // unless it needs a key, since every lock gets its key placed.
        bool HasEdgesLeft() const
        {
            for (const Edge* e : Next)
                if (!IsFinished(*e))
                    return true;
            return false;
        }

        // A guaranteed room that no enclosing subgraph has visited was passed before a no return edge. It is
        // behind the player, so it is not explored again. One an enclosing subgraph has visited is still walked
        // into, to join back to it.
        bool IsBehind(int node) const
        {
            if (!Guaranteed.Contains(node) || Visited.Contains(node))
                return false;
            for (const State* parent = Parent.get(); parent; parent = parent->Parent.get())
            {
                if (parent->Visited.Contains(node))
                    return false;
            }
            return true;
        }

        State PlaceKey(const Node& item, const Key& key) const
        {
            State result = *this;
            result.SpareItems.Remove(item.Id);
            result.ItemToKey.Add(item.Id, key.Id);
            result.Keys.Add(key.Id);
            result.AppendLog("Place " + key.ToString() + " at " + item.ToString());
            return result;
        }

        State UseKey(const Edge* unlock, const std::vector<Key>& keys) const
        {
            State result = *this;
            result.Next.Remove(unlock);
            for (const auto& k : keys)
                result.Keys.Remove(k.Id);
            return result;
        }

        State AddLog(const std::string& message) const
        {
            State result = *this;
            result.AppendLog(message);
            return result;
        }

        int Depth() const
        {
            int depth = 0;
            for (const State* p = Parent.get(); p; p = p->Parent.get())
                depth++;
            return depth;
        }

        std::string JoinedLog() const
        {
            std::vector<const std::string*> lines;
            for (const LogEntry* e = Log.get(); e; e = e->Prev.get())
                lines.push_back(&e->Text);
            std::string result;
            for (auto it = lines.rbegin(); it != lines.rend(); ++it)
                result += (it == lines.rbegin() ? "" : "\n") + **it;
            return result;
        }

    private:
        void Reset(const std::vector<int>& guaranteed, const std::vector<int>& keys)
        {
            Visited = {};
            Guaranteed = {};
            for (int g : guaranteed)
                Guaranteed.Add(g);
            Keys = {};
            for (int k : keys)
                Keys.Add(k);
            Next = {};
            OneWay = {};
            SpareItems = {};
        }

        State Join(const State* joinParent) const
        {
            State result = *this;
            const State* curr = this;
            int depth = Depth();
            do
            {
                curr = curr->Parent.get();
                if (!curr)
                    throw std::invalid_argument("Parent to join with not found");

                result.Visited.UnionWith(curr->Visited);
                result.Guaranteed.UnionWith(curr->Guaranteed);
                result.Crossed.UnionWith(curr->Crossed);
                result.Keys.AddRange(curr->Keys);
                result.Next.UnionWith(curr->Next);
                result.OneWay.UnionWith(curr->OneWay);
                result.SpareItems.UnionWith(curr->SpareItems);
                result.AppendLog(TransformLogMessage(depth, "Join back to parent"), false);

                for (int si : result.SpareItems)
                {
                    int k;
                    if (result.ItemToKey.TryGetValue(si, k))
                        throw std::logic_error("spare item holds a key");
                }

                depth--;
            } while (curr != joinParent);
            result.Parent = joinParent->Parent;
            return result;
        }

        bool IsEdgeVisited(const Edge& edge) const
        {
            return (Visited.Contains(edge.Source.Id) || IsBehind(edge.Source.Id)) &&
                (Visited.Contains(edge.Destination.Id) || IsBehind(edge.Destination.Id));
        }

        bool IsFinished(const Edge& edge) const
        {
            int far = Visited.Contains(edge.Source.Id) ? edge.Destination.Id : edge.Source.Id;
            if (Visited.Contains(far))
                return edge.RequiredKeys.empty();
            return Guaranteed.Contains(far);
        }

        static std::string TransformLogMessage(int depth, const std::string& message)
        {
            return std::string(depth * 2, ' ') + message;
        }

        void AppendLog(const std::string& message, bool indent = true)
        {
            Log = std::make_shared<const LogEntry>(LogEntry{indent ? TransformLogMessage(Depth(), message) : message, Log});
        }
    };

    struct RouteFinder::ChecklistItem
    {
        const routing::Edge* Edge;
        std::vector<Key> Have;
        std::vector<Key> Need;
    };

    // ---- RouteFinder.Find
    Route RouteFinder::Find(GraphPtr input) const
    {
        State state(input.get());
        state = DoSubgraph(state, input->Start, false, 0);
        auto route = GetRoute(state);
        route.Graph = input;

        // Post-generation validation: a route that visits all nodes may still be softlockable if consumable keys
        // can be used in a wrong order. The solver explores all orderings to detect this, within its step budget
        // (C#: 5 s); out of budget Check throws RouteOutOfSteps (or, AcceptOutOfSteps, accepts the route).
        if (route.AllNodesVisited)
        {
            auto result = Check(route);
            if (HasFlag(result, RouteSolverResult::PotentialSoftlock))
                return Route(route.Graph, false, route.ItemToKey, route.Log);
        }
        return route;
    }

    Route RouteFinder::GetRoute(const State& state, bool withLog)
    {
        // The graph pointer is filled by Find; ValidateState's solver only needs a non-owning one.
        return Route(GraphPtr(GraphPtr(), state.Input), !state.HasEdgesLeft(), state.ItemToKey,
                     withLog ? state.JoinedLog() : std::string());
    }

    RouteFinder::State RouteFinder::DoSubgraph(State state, const Node& start, bool fork, int depth) const
    {
        auto guaranteedRequirements = GetGuaranteedRequirements(state, start);
        std::vector<int> keys, rooms;
        for (const auto& r : guaranteedRequirements)
            (r.IsKey() ? keys : rooms).push_back(r.Id());

        state = state.AddLog((fork ? "Begin fork " : "Begin subgraph ") + start.ToString());
        state = fork ? state.Fork(rooms, keys) : state.Clear(rooms, keys);
        state = state.VisitNode(start);

        return Fulfill(state, depth);
    }

    RouteFinder::State RouteFinder::Fulfill(State state, int depth) const
    {
        if (_options.DebugDepthLimit && depth >= *_options.DebugDepthLimit)
            throw RouteFinderException("Depth limit reached");

        state = Expand(state);

        // Choose to go down one way paths first
        state = FollowOneWayExits(state, depth);

        // Choose a door to open
        State bestState = state;
        auto edgeToRequiredKeys = SortEdgesWithRequirements(state);
        for (const auto& required : edgeToRequiredKeys)
        {
            // TODO do something better here (C#)
            for (int retries = 0; retries < 10; retries++)
            {
                auto slots = FindAvailableSlots(state, required, retries);
                if (!slots)
                    continue;

                State newState = state;
                for (size_t i = 0; i < required.size(); i++)
                    newState = newState.PlaceKey((*slots)[i], required[i]);

                State finalState = Fulfill(newState, depth + 1);
                if (!ValidateState(finalState))
                    continue;

                if (!finalState.HasEdgesLeft() && finalState.OneWay.Empty())
                    return finalState;
                else if (finalState.ItemToKey.Count() > bestState.ItemToKey.Count())
                    bestState = finalState;
            }
        }

        // If we have left over locked edges, don't bother continuing to next sub graph
        if (state.HasEdgesLeft())
        {
            if (_options.DebugDeadendCallback)
                _options.DebugDeadendCallback(CreateDeadEndInfo(state));
            return state;
        }

        return FollowNoReturnExits(bestState, depth);
    }

    // C#: shuffles the locked edges' key lists, then sorts them (unstably) by how many reusable keys of each are
    // already placed. Here: the same sort key, ties by each edge's own random priority.
    std::vector<std::vector<Key>> RouteFinder::SortEdgesWithRequirements(const State& state) const
    {
        struct Entry
        {
            int Placed;
            uint64_t Priority;
            const routing::Edge* Edge;
            std::vector<Key> Keys;
        };
        auto countPlacedKeys = [&](const std::vector<Key>& keys) {
            int result = 0;
            for (const auto& k : keys)
                if (k.Kind == KeyKind::Reusuable && !state.ItemToKey.GetKeysContainingValue(k.Id).empty())
                    result++;
            return result;
        };

        std::vector<Entry> next;
        for (const Edge* e : state.Next)
        {
            auto keys = GetRequiredKeys(state, *e);
            if (keys.empty())
                continue;
            int placed = countPlacedKeys(keys);
            next.push_back({placed, Priority(_seed, {"door", StableName(e->Source), StableName(e->Destination)}), e, std::move(keys)});
        }
        std::sort(next.begin(), next.end(), [](const Entry& a, const Entry& b) {
            if (a.Placed != b.Placed)
                return a.Placed < b.Placed;
            if (a.Priority != b.Priority)
                return a.Priority < b.Priority;
            return EdgeLess()(a.Edge, b.Edge);
        });

        std::vector<std::vector<Key>> result;
        for (auto& e : next)
            result.push_back(std::move(e.Keys));
        return result;
    }

    RouteFinder::State RouteFinder::Expand(State state)
    {
        while (true)
        {
            auto [newState, satisfied] = TakeNextNodes(state);
            if (satisfied.empty())
                break;

            for (const Edge* e : satisfied)
            {
                if (newState.Visited.Contains(e->Source.Id))
                {
                    if (newState.Visited.Contains(e->Destination.Id) || newState.IsBehind(e->Destination.Id))
                        continue;

                    if (e->Kind == EdgeKind::OneWay || e->Kind == EdgeKind::NoReturn)
                        newState = newState.AddOneWay(e);
                    else
                        newState = newState.VisitNode(e->Destination);
                }
                else if (!newState.IsBehind(e->Source.Id))
                {
                    newState = newState.VisitNode(e->Source);
                }
            }
            state = newState;
        }
        return state;
    }

    std::vector<Key> RouteFinder::GetRequiredKeys(const State& state, const Edge& edge)
    {
        auto required = GetMissingKeys(state, state.Keys, edge);
        KeyBag newKeys = state.Keys;
        for (const auto& k : required)
            newKeys.Add(k.Id);
        for (const Edge* n : state.Next)
        {
            if (n == &edge)
                continue;

            auto missingKeys = GetMissingKeys(state, newKeys, *n);
            if (missingKeys.empty())
            {
                missingKeys = GetMissingKeys(state, state.Keys, *n);
                for (const auto& k : missingKeys)
                {
                    if (k.Kind == KeyKind::Consumable)
                        required.push_back(k);
                }
            }
        }
        return required;
    }

    std::vector<Key> RouteFinder::GetMissingKeys(const State& state, const KeyBag& keys, const Edge& edge)
    {
        std::vector<Key> required;
        for (const auto& g : GroupKeys(edge.RequiredKeys))
        {
            const Key& key = *g.first;
            int have = keys.GetCount(key.Id);
            int need = key.Kind == KeyKind::Removable ? GetRemovableKeyCount(state, key, edge) : g.second;
            need -= have;
            for (int i = 0; i < need; i++)
                required.push_back(key);
        }
        return required;
    }

    // C#: shuffles the spare items, then gives each key the first one it fits. Here each key takes the fitting
    // spare item with the lowest Priority(seed, "slot", key, item, attempt): its own random order of the items, so
    // an item added or taken away moves only the keys that would pick it. attempt is the C#'s retry number, which
    // reshuffled.
    std::optional<std::vector<Node>> RouteFinder::FindAvailableSlots(const State& state, const std::vector<Key>& keys, int attempt) const
    {
        if (state.SpareItems.Count() < (int)keys.size())
            return std::nullopt;

        std::vector<const Node*> available;
        for (int id : state.SpareItems)
            available.push_back(&state.Input->GetNode(id));
        std::vector<Node> result;
        for (const auto& key : keys)
        {
            int best = -1;
            uint64_t bestPriority = 0;
            const std::string keyName = StableName(key);
            for (size_t j = 0; j < available.size(); j++)
            {
                int itemGroup = available[j]->Group;
                if ((itemGroup & key.Group) != key.Group)
                    continue;
                uint64_t p = Priority(_seed, {"slot", keyName, StableName(*available[j]), attempt});
                if (best == -1 || p < bestPriority)   // ties: the lower id (available is ascending)
                {
                    best = (int)j;
                    bestPriority = p;
                }
            }
            if (best == -1)
                return std::nullopt;
            result.push_back(*available[best]);
            available.erase(available.begin() + best);
        }
        return result;
    }

    // C#: shuffles the one-way exits and takes the first; here the one with the lowest priority.
    RouteFinder::State RouteFinder::FollowOneWayExits(State state, int depth) const
    {
        const Edge* e = nullptr;
        uint64_t bestPriority = 0;
        for (const Edge* x : state.OneWay)
        {
            if (x->Kind != EdgeKind::OneWay)
                continue;
            uint64_t p = Priority(_seed, {"oneway", StableName(x->Source), StableName(x->Destination)});
            if (!e || p < bestPriority)
            {
                e = x;
                bestPriority = p;
            }
        }
        if (e)
        {
            state = state.RemoveOneWay(e);
            state = DoSubgraph(state, e->Destination, true, depth);
        }
        return state;
    }

    // C#: shuffles the no return exits; here ascending priority (ties in edge order).
    RouteFinder::State RouteFinder::FollowNoReturnExits(State state, int depth) const
    {
        std::vector<std::pair<uint64_t, const Edge*>> subGraphs;
        for (const Edge* x : state.OneWay)
            if (x->Kind == EdgeKind::NoReturn)
                subGraphs.emplace_back(Priority(_seed, {"noreturn", StableName(x->Source), StableName(x->Destination)}), x);
        std::stable_sort(subGraphs.begin(), subGraphs.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (const auto& [priority, e] : subGraphs)
        {
            (void)priority;
            state = state.RemoveOneWay(e);
            // Crossing a no return edge a second time means the graph led back before it, and the area past it
            // has already been routed.
            if (state.Crossed.Contains(e))
                continue;
            state = state.Cross(e);
            state = DoSubgraph(state, e->Destination, false, depth);
        }
        return state;
    }

    std::pair<RouteFinder::State, std::vector<const Edge*>> RouteFinder::TakeNextNodes(State state)
    {
        std::vector<const Edge*> result;
        while (true)
        {
            const Edge* edge = nullptr;
            for (const Edge* x : state.Next)
            {
                if (IsSatisfied(state, *x))
                {
                    edge = x;
                    break;
                }
            }
            if (!edge)
                break;

            result.push_back(edge);

            // Remove any keys from inventory if they are consumable
            std::vector<Key> consumableKeys;
            for (const auto& k : edge->RequiredKeys)
                if (k.Kind == KeyKind::Consumable)
                    consumableKeys.push_back(k);
            state = state.UseKey(edge, consumableKeys);
        }
        return {state, result};
    }

    // The minimum number of times this removable key is needed to reach the edge's destination from the start.
    // (The visited set is shared across branches, as in the C#.)
    int RouteFinder::GetRemovableKeyCount(const State& state, const Key& key, const Edge& edge)
    {
        NodeSet visited;
        const Graph& graph = *state.Input;
        std::function<int(const Node&, int)> internal = [&](const Node& input, int count) -> int {
            if (!visited.Add(input.Id))
                return -1;

            if (input == graph.Start)
                return count;

            std::optional<int> min;
            for (const Edge* e : graph.GetApplicableEdgesTo(input))
            {
                const Node& other = e->Inverse(input);
                int newCount = count + (int)std::count(e->RequiredKeys.begin(), e->RequiredKeys.end(), key);
                int r = internal(other, newCount);
                if (r != -1)
                    min = min ? std::min(*min, r) : r;
            }
            return min ? *min : -1;
        };
        return internal(edge.Destination, 0);
    }

    // ---- Reach (RouteFinder.Reach): walks from the start towards a target, never entering one room, or never
    // picking up one key. Everything else is assumed to go the player's way, so a requirement is only claimed when
    // it truly cannot be avoided: a slot with no key yet can hold any key that fits its group and could still go
    // there, consumable keys never run out, and an unlocked two-way door can be walked back through.
    class RouteFinder::Reach
    {
    public:
        struct Touched
        {
            NodeSet Rooms;
            SortedSet<int> Keys;
        };

        Reach(const State& state, const Node& target) : _state(state), _target(target)
        {
            for (const auto& e : state.Input->Edges)
                for (const auto& k : e.RequiredKeys)
                    _usedKeys.Add(k.Id);
        }

        // The rooms and keys touched on the way to the target, or nothing if it cannot be reached.
        std::optional<Touched> Walk(std::optional<int> withoutRoom, std::optional<int> withoutKey)
        {
            using Waiting = std::map<int, std::vector<std::pair<const Edge*, int>>>;
            const Graph& graph = *_state.Input;
            NodeSet visited;
            SortedSet<int> keys;
            std::deque<int> queue;
            std::vector<std::pair<const Edge*, int>> retry;   // a stack
            // A shut edge waits on one requirement it is missing, and is retried once that is met.
            Waiting waitingOnRoom, waitingOnKey;

            // Picking up an item always takes the key placed in it, so withholding a key means avoiding every
            // item that holds it.
            auto isAvoided = [&](int node) {
                if (withoutRoom && node == *withoutRoom)
                    return true;
                int placed;
                return withoutKey && _state.ItemToKey.TryGetValue(node, placed) && placed == *withoutKey;
            };
            auto wait = [](Waiting& waiting, int missing, const Edge* edge, int to) {
                waiting[missing].emplace_back(edge, to);
            };
            auto release = [&](Waiting& waiting, int met) {
                auto it = waiting.find(met);
                if (it == waiting.end())
                    return;
                auto edges = std::move(it->second);
                waiting.erase(it);
                for (const auto& e : edges)
                    retry.push_back(e);
            };
            auto addKey = [&](int key) {
                if (keys.Add(key))
                    release(waitingOnKey, key);
            };
            auto visit = [&](int node) {
                if (!visited.Add(node))
                    return;

                queue.push_back(node);
                release(waitingOnRoom, node);
                if (!graph.GetNode(node).IsItem())
                    return;

                int placed;
                if (_state.ItemToKey.TryGetValue(node, placed))
                {
                    addKey(placed);
                    return;
                }
                for (int key : GetSlotKeys(graph.GetNode(node)))
                {
                    if (!withoutKey || key != *withoutKey)
                        addKey(key);
                }
            };
            auto follow = [&](const Edge* edge, int to) {
                if (visited.Contains(to) || isAvoided(to))
                    return;

                // An unlock two way door only opens from its source side.
                if (edge->Kind == EdgeKind::UnlockTwoWay && !visited.Contains(edge->Source.Id))
                {
                    wait(waitingOnRoom, edge->Source.Id, edge, to);
                    return;
                }
                for (const auto& r : edge->Requires)
                {
                    if (r.IsKey())
                    {
                        if (!keys.Contains(r.Id()))
                        {
                            wait(waitingOnKey, r.Id(), edge, to);
                            return;
                        }
                    }
                    else if (!visited.Contains(r.Id()))
                    {
                        wait(waitingOnRoom, r.Id(), edge, to);
                        return;
                    }
                }
                visit(to);
            };

            if (isAvoided(graph.Start.Id))
                return std::nullopt;

            visit(graph.Start.Id);
            while (!visited.Contains(_target.Id))
            {
                if (!retry.empty())
                {
                    auto [edge, to] = retry.back();
                    retry.pop_back();
                    follow(edge, to);
                }
                else if (!queue.empty())
                {
                    const Node& node = graph.GetNode(queue.front());
                    queue.pop_front();
                    for (const Edge* edge : graph.GetEdgesFrom(node))
                        follow(edge, edge->Destination.Id);
                    for (const Edge* edge : graph.GetEdgesTo(node))
                    {
                        if (edge->Kind == EdgeKind::TwoWay || edge->Kind == EdgeKind::UnlockTwoWay)
                            follow(edge, edge->Source.Id);
                    }
                }
                else
                {
                    return std::nullopt;
                }
            }
            return Touched{visited, keys};
        }

    private:
        const State& _state;
        const Node& _target;
        SortedSet<int> _usedKeys;
        std::map<int, std::vector<int>> _slotKeys;

        // A reusable key has one copy, so once placed no empty slot can hold it.
        const std::vector<int>& GetSlotKeys(const Node& item)
        {
            auto it = _slotKeys.find(item.Id);
            if (it != _slotKeys.end())
                return it->second;
            std::vector<int> result;
            for (int id : _usedKeys)
            {
                const Key& x = _state.Input->GetKey(id);
                if ((item.Group & x.Group) != x.Group)
                    continue;
                if (x.Kind == KeyKind::Reusuable && !_state.ItemToKey.GetKeysContainingValue(x.Id).empty())
                    continue;
                result.push_back(x.Id);
            }
            return _slotKeys[item.Id] = std::move(result);
        }
    };

    // What the player must have done to reach the root: each room some edge requires, and each reusable key,
    // without which the root cannot be reached. Testing one at a time keeps the answer independent of node order
    // and cycles, and a way in that needs something only reachable past the root never counts.
    std::vector<Requirement> RouteFinder::GetGuaranteedRequirements(const State& state, const Node& root)
    {
        const Graph& graph = *state.Input;
        std::vector<Requirement> result;
        if (root == graph.Start)
            return result;

        Reach reach(state, root);
        auto touched = reach.Walk(std::nullopt, std::nullopt);
        if (!touched)
            return result;

        // Anything the open walk reached the root without touching can be done without.
        NodeSet rooms;
        for (const auto& e : graph.Edges)
            for (const auto& x : e.RequiredNodes)
                if (x != root && touched->Rooms.Contains(x.Id))
                    rooms.Add(x.Id);
        for (int room : rooms)
        {
            if (!reach.Walk(room, std::nullopt))
                result.emplace_back(graph.GetNode(room));
        }
        for (int keyId : touched->Keys)
        {
            const Key& key = graph.GetKey(keyId);
            if (key.Kind != KeyKind::Reusuable)
                continue;
            if (!reach.Walk(std::nullopt, keyId))
                result.emplace_back(key);
        }
        return result;
    }

    RouteFinder::ChecklistItem RouteFinder::GetChecklistItem(const State& state, const Edge& edge)
    {
        ChecklistItem result{&edge, {}, {}};
        for (const auto& g : GroupKeys(edge.RequiredKeys))
        {
            const Key& key = *g.first;
            int need = g.second;
            int have = state.Keys.GetCount(key.Id);

            if (key.Kind == KeyKind::Removable)
                need = GetRemovableKeyCount(state, key, edge);

            int missing = std::max(0, need - have);
            for (int i = 0; i < missing; i++)
                result.Need.push_back(key);

            int progress = std::min(have, need);
            for (int i = 0; i < progress; i++)
                result.Have.push_back(key);
        }
        return result;
    }

    bool RouteFinder::ValidateState(const State& state) const
    {
        auto route = GetRoute(state, false);
        // The solver can only meaningfully validate a route once every key in the graph has been placed on an
        // item. NoReturn subgraphs are processed one at a time with a fresh state (Clear resets
        // Visited/Next/OneWay), so a completed subgraph has Next empty even while keys for other, not-yet-
        // processed subgraphs are still unplaced. Running the solver on such a partial route gives false
        // positives. Gate on all keys being placed instead. See TwoRoutes for the regression this guards.
        //
        // (C#: early backtracking via a scoped solver was investigated but proved too expensive on large graphs;
        // the post-generation check in Find() remains the safety net.)
        if (!AllKeysPlaced(route))
            return true;

        // C#: unbounded here; bounded by the same budget as Find's check.
        auto flags = Check(route);
        return !HasFlag(flags, RouteSolverResult::PotentialSoftlock);
    }

    // Not in C#: the solver under the options - its interrupt, its report, and out of steps either the route accepted
    // (AcceptOutOfSteps, the C#'s timeout) or RouteOutOfSteps thrown (the caller's attempt fails as a whole, so no
    // route ever depends on how far a solver got)
    RouteSolverResult RouteFinder::Check(const Route& route) const
    {
        uint64_t steps = 0;
        auto flags = RouteSolver(_options.SolverStepBudget, &_options.Interrupt).Solve(route, {}, &steps);
        if (_options.OnSolverCheck)
            _options.OnSolverCheck(steps, flags);
        if (HasFlag(flags, RouteSolverResult::OutOfSteps))
        {
            if (!_options.AcceptOutOfSteps)
                throw RouteOutOfSteps(steps);
            return RouteSolverResult::Ok;
        }
        return flags;
    }

    bool RouteFinder::AllKeysPlaced(const Route& route)
    {
        for (const auto& key : route.Graph->Keys)
        {
            if (route.ItemToKey.GetKeysContainingValue(key.Id).empty())
                return false;
        }
        return true;
    }

    DeadEndInfo RouteFinder::CreateDeadEndInfo(const State& state)
    {
        DeadEndInfo info;
        std::map<int, std::pair<int, int>> keyNeeds;   // key id -> (edge count, total copies)

        for (const Edge* edge : state.Next)
        {
            auto checklistItem = GetChecklistItem(state, *edge);
            info.StuckEdges.push_back({*edge, checklistItem.Need});

            for (const auto& g : GroupKeys(checklistItem.Need))
            {
                auto& need = keyNeeds[g.first->Id];
                need.first++;
                need.second += g.second;
            }
        }

        const Graph& graph = *state.Input;
        for (const auto& [keyId, need] : keyNeeds)
        {
            const Key& key = graph.GetKey(keyId);
            // Reusable keys only need 1 placement to serve all edges
            int copiesNeeded = key.Kind == KeyKind::Reusuable ? 1 : need.second;
            int compatible = 0, spareCompatible = 0;
            for (const auto& item : graph.Nodes)
                if (item.Kind == NodeKind::Item && (item.Group & key.Group) == key.Group)
                    compatible++;
            for (int id : state.SpareItems)
                if ((graph.GetNode(id).Group & key.Group) == key.Group)
                    spareCompatible++;
            info.KeyShortages.push_back({key, need.first, copiesNeeded, compatible, spareCompatible});
        }

        info.VisitedNodeCount = state.Visited.Count();
        info.SpareItemCount = state.SpareItems.Count();
        info.PlacedKeyCount = state.ItemToKey.Count();
        return info;
    }

    bool RouteFinder::IsSatisfied(const State& state, const Edge& edge)
    {
        auto checklistItem = GetChecklistItem(state, edge);
        if (!checklistItem.Need.empty())
            return false;

        for (const auto& x : edge.RequiredNodes)
            if (!state.Visited.Contains(x.Id) && !state.Guaranteed.Contains(x.Id))
                return false;
        return true;
    }

    // ---- DeadEndInfo.cs
    std::string DeadEndInfo::ToString() const
    {
        std::string s = "Dead end: " + std::to_string(VisitedNodeCount) + " nodes visited, " +
            std::to_string(PlacedKeyCount) + " keys placed, " + std::to_string(SpareItemCount) + " spare items";
        auto kindName = [](KeyKind k) {
            return k == KeyKind::Reusuable ? "Reusuable" : k == KeyKind::Consumable ? "Consumable" : "Removable";
        };
        if (!StuckEdges.empty())
        {
            s += "\n  " + std::to_string(StuckEdges.size()) + " stuck edge(s):";
            for (const auto& e : StuckEdges)
            {
                std::string keys;
                for (size_t i = 0; i < e.MissingKeys.size(); i++)
                    keys += (i ? ", " : "") + e.MissingKeys[i].Label + " (" + kindName(e.MissingKeys[i].Kind) + ")";
                s += "\n    " + e.Edge.Source.Label + " --> " + e.Edge.Destination.Label + ": needs [" + keys + "]";
            }
        }
        if (!KeyShortages.empty())
        {
            s += "\n  Key shortage(s):";
            for (const auto& k : KeyShortages)
            {
                s += "\n    " + k.Key.Label + " (" + kindName(k.Key.Kind) + "): needed by " + std::to_string(k.EdgeCount) +
                    " edge(s), " + std::to_string(k.TotalCopiesNeeded) + " copy needed, " +
                    std::to_string(k.CompatibleItemCount) + " compatible item(s) in graph, " +
                    std::to_string(k.SpareCompatibleItemCount) + " currently spare";
                if (k.IsStructurallyImpossible())
                    s += "\n      *** STRUCTURALLY IMPOSSIBLE: not enough compatible items ***";
                else if (k.SpareCompatibleItemCount == 0)
                    s += "\n      *** NO SPARE COMPATIBLE ITEMS: all compatible items already have keys placed ***";
            }
        }
        return s;
    }
}
