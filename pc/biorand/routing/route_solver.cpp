// BioRand key routing: RouteSolver.cs, Route.cs and the ItemToKey dictionary (see route.h).
#include "route.h"
#include "rng.h"
#include "sorted_set.h"

#include <set>

namespace biorand::routing
{
    // ---- Collections/ImmutableOneToManyDictionary.cs
    const std::vector<int>& OneToManyDictionary::GetKeysContainingValue(int key) const
    {
        static const std::vector<int> none;
        auto it = _valueToKeys.find(key);
        return it == _valueToKeys.end() ? none : it->second;
    }

    void OneToManyDictionary::Add(int item, int key)
    {
        if (!_keyToValue.emplace(item, key).second)
            throw std::invalid_argument("item #" + std::to_string(item) + " already holds a key");
        auto& items = _valueToKeys[key];
        items.insert(std::lower_bound(items.begin(), items.end(), item), item);
    }

    // ---- Route.cs
    std::optional<Key> Route::GetItemContents(const Node& item) const
    {
        int key;
        if (ItemToKey.TryGetValue(item.Id, key))
            return Graph->GetKey(key);
        return std::nullopt;
    }

    std::vector<Node> Route::GetItemsContainingKey(const Key& key) const
    {
        std::vector<Node> result;
        for (int id : ItemToKey.GetKeysContainingValue(key.Id))
            result.push_back(Graph->GetNode(id));
        return result;
    }

    RouteSolverResult Route::Solve() const
    {
        return RouteSolver::Default().Solve(*this);
    }

    // ---- RouteSolver.cs
    namespace
    {
        using Blocked = std::set<std::pair<int, int>>;

        // C#: OperationCanceledException from the CancellationToken; here the step budget.
        struct BudgetExhausted
        {
        };

        class SolverState
        {
        public:
            const Route* Route_ = nullptr;
            NodeSet Visited;
            EdgeSet Next;
            KeyBag Keys;
            const Blocked* Blocked_ = nullptr;

            SolverState Visit(const std::vector<const Edge*>& edges) const
            {
                if (edges.empty())
                    return *this;

                // Destinations, then sources; a node two of the edges share is listed (and its key added) twice,
                // as in the C#.
                std::vector<int> newNodes;
                for (const Edge* e : edges)
                    if (!Visited.Contains(e->Destination.Id))
                        newNodes.push_back(e->Destination.Id);
                for (const Edge* e : edges)
                    if (!Visited.Contains(e->Source.Id))
                        newNodes.push_back(e->Source.Id);

                SolverState result = *this;
                for (int n : newNodes)
                    result.Visited.Add(n);
                for (const Edge* e : edges)
                    result.Next.Remove(e);
                const Graph& graph = *Route_->Graph;
                for (int n : newNodes)
                {
                    for (const Edge* e : graph.GetApplicableEdgesFrom(graph.GetNode(n)))
                    {
                        if (result.Visited.Contains(e->Source.Id) && result.Visited.Contains(e->Destination.Id))
                            continue;
                        if (Blocked_ && Blocked_->count({e->Source.Id, e->Destination.Id}))
                            continue;
                        result.Next.Add(e);
                    }
                }
                for (int n : newNodes)
                {
                    int key;
                    if (Route_->ItemToKey.TryGetValue(n, key))
                        result.Keys.Add(key);
                }
                return result;
            }

            SolverState UseKeys(const std::vector<int>& keys) const
            {
                SolverState result = *this;
                for (int k : keys)
                    result.Keys.Remove(k);
                return result;
            }
        };

        class Solver
        {
        public:
            Solver(uint64_t budget, const std::function<bool(uint64_t)>* interrupt) : _budget(budget), _interrupt(interrupt) {}
            uint64_t Steps = 0;

            // Recursively tries all orderings of consumable key usage. True only if ALL orderings lead to every
            // reachable node being visited.
            bool TrySolve(SolverState state)
            {
                Step();
                state = Expand(state);

                auto key = GetStateKey(state);
                auto it = _cache.find(key);
                if (it != _cache.end())
                    return it->second;

                bool result = TrySolveCore(state);
                _cache[key] = result;
                return result;
            }

        private:
            uint64_t _budget;
            const std::function<bool(uint64_t)>* _interrupt;
            // C#: a Dictionary<string, bool> keyed by the state's text; here by two independent 64-bit hashes of
            // the same content (a false hit needs a 128-bit collision), which keeps the cache small.
            std::map<std::pair<uint64_t, uint64_t>, bool> _cache;

            void Step()
            {
                if (++Steps > _budget)
                    throw BudgetExhausted();
                if (!(Steps & 4095) && _interrupt && *_interrupt && (*_interrupt)(Steps))
                    throw RouteInterrupted(Steps);
            }

            bool TrySolveCore(SolverState state)
            {
                Step();
                std::vector<const Edge*> possibleWays;
                for (const Edge* e : state.Next)
                    if (HasAllKeys(state, *e))
                        possibleWays.push_back(e);

                // Non-consumable edges first: always safe, reusable keys are not used up.
                std::vector<const Edge*> safeWays, consumableWays;
                for (const Edge* e : possibleWays)
                {
                    bool consumes = false;
                    for (const auto& k : e->RequiredKeys)
                        consumes |= k.Kind == KeyKind::Consumable;
                    (consumes ? consumableWays : safeWays).push_back(e);
                }
                if (!safeWays.empty())
                {
                    for (const Edge* way : safeWays)
                        state = state.Visit({way});

                    // Visiting may have revealed new rooms with new edges.
                    return TrySolve(state);
                }

                // Only consumable-key edges remain
                if (consumableWays.empty())
                {
                    // No more progress possible: success if nothing is left pending
                    return state.Next.Empty();
                }

                // ALL orderings must succeed: if the player could pick a wrong door first and get stuck, the route
                // is softlockable. Edge order, so the budget runs out at the same place everywhere.
                for (const Edge* way : consumableWays)
                {
                    std::vector<int> consumeKeys;
                    for (const auto& k : way->RequiredKeys)
                        if (k.Kind == KeyKind::Consumable)
                            consumeKeys.push_back(k.Id);
                    SolverState newState = state.UseKeys(consumeKeys).Visit({way});
                    if (!TrySolve(newState))
                        return false;
                }
                return true;
            }

            static std::pair<uint64_t, uint64_t> GetStateKey(const SolverState& state)
            {
                // visited | keys | next, as the C# string, hashed two ways
                uint64_t a = 0xCBF29CE484222325ull, b = 0x84222325CBF29CE4ull;
                auto put = [&](int64_t v) {
                    a = (a ^ (uint64_t)v) * 0x100000001B3ull;
                    b = Mix64(b ^ (uint64_t)v);
                };
                for (int n : state.Visited)
                    put(n);
                put(-1);
                for (const auto& kv : state.Keys.Counts())
                {
                    put(kv.first);
                    put(kv.second);
                }
                put(-2);
                for (const Edge* e : state.Next)
                {
                    put(e->Source.Id);
                    put(e->Destination.Id);
                    put((int)e->Kind);
                }
                return {Mix64(a), b};
            }

            SolverState Expand(SolverState state)
            {
                std::vector<const Edge*> newVisits;
                do
                {
                    Step();
                    newVisits.clear();
                    for (const Edge* e : state.Next)
                    {
                        if (!e->RequiredKeys.empty())
                            continue;
                        bool all = true;
                        for (const auto& n : e->RequiredNodes)
                            all &= state.Visited.Contains(n.Id);
                        if (all)
                            newVisits.push_back(e);
                    }
                    state = state.Visit(newVisits);
                } while (!newVisits.empty());
                return state;
            }

            static bool HasAllKeys(const SolverState& state, const Edge& edge)
            {
                for (const auto& g : GroupKeys(edge.RequiredKeys))
                    if (state.Keys.GetCount(g.first->Id) < g.second)
                        return false;
                return true;
            }
        };

        SolverState Begin(const Route& route, const Blocked* blocked)
        {
            SolverState state;
            state.Route_ = &route;
            state.Blocked_ = blocked;
            const Graph& graph = *route.Graph;
            state.Visited.Add(graph.Start.Id);
            for (const Edge* e : graph.GetApplicableEdgesFrom(graph.Start))
                if (!blocked || !blocked->count({e->Source.Id, e->Destination.Id}))
                    state.Next.Add(e);
            return state;
        }
    }

    RouteSolverResult RouteSolver::Solve(const Route& route, const std::vector<Edge>& blockedEdges, uint64_t* stepsUsed) const
    {
        Blocked blocked;
        for (const auto& e : blockedEdges)
            blocked.insert({e.Source.Id, e.Destination.Id});
        auto state = Begin(route, blockedEdges.empty() ? nullptr : &blocked);
        Solver solver(_stepBudget, _interrupt);
        if (_interrupt && *_interrupt && (*_interrupt)(0))
            throw RouteInterrupted(0);
        RouteSolverResult result;
        try
        {
            result = solver.TrySolve(state)
                ? RouteSolverResult::Ok
                : RouteSolverResult::PotentialSoftlock | RouteSolverResult::NodesRemaining;
        }
        catch (const BudgetExhausted&)
        {
            // Out of budget: no answer (the C# accepted the route on timeout; RouteFinder decides). Softlockable
            // routes are usually refuted early; proving a safe one can take every ordering.
            result = RouteSolverResult::OutOfSteps;
            solver.Steps = _stepBudget;
        }
        if (stepsUsed)
            *stepsUsed = solver.Steps;
        return result;
    }
}
