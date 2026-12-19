// BioRand key routing: the route finder, its result and the softlock solver (C++ port of
// IntelOrca.Biohazard.BioRand.Common/Routing: Route.cs, RouteFinder.cs, RouteFinderOptions.cs, RouteSolver.cs,
// RouteSolverResult.cs, DeadEndInfo.cs, RouteFinderException.cs; see graph.h for the version and licence).
//
// Usage: build a graph (GraphBuilder), then RouteFinder(seed).Find(graph) -> Route: AllNodesVisited says whether
// every lock got its key and the route is softlock-free; ItemToKey says which key is in which item slot. Equal graph +
// seed + options give the same route on every machine (rng.h). A softlock check that runs out of solver steps makes
// Find throw RouteOutOfSteps (the caller tries another seed), unless RouteFinderOptions::AcceptOutOfSteps (the C#'s
// behaviour: accept the route).
#pragma once

#include "graph.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace biorand::routing
{
    class KeyBag;   // sorted_set.h (internal)

    // ---- RouteSolverResult.cs (flags)
    enum class RouteSolverResult : int
    {
        Ok = 0,
        NodesRemaining = 1 << 0,
        PotentialSoftlock = 1 << 1,
        OutOfSteps = 1 << 2,   // not in C#: the step budget ran out before the solver could tell (it was a timeout there)
    };
    inline RouteSolverResult operator|(RouteSolverResult a, RouteSolverResult b) { return (RouteSolverResult)((int)a | (int)b); }
    inline bool HasFlag(RouteSolverResult v, RouteSolverResult flag) { return ((int)v & (int)flag) == (int)flag; }

    // ---- Collections/ImmutableOneToManyDictionary.cs, as Route.ItemToKey uses it: item id -> key id (one key per
    // item), and key id -> the item ids holding it. Ordered maps: iteration is by id, never hash order.
    class OneToManyDictionary
    {
    public:
        int Count() const { return (int)_keyToValue.size(); }
        bool TryGetValue(int item, int& key) const
        {
            auto it = _keyToValue.find(item);
            if (it == _keyToValue.end())
                return false;
            key = it->second;
            return true;
        }
        // The item ids holding the key, ascending.
        const std::vector<int>& GetKeysContainingValue(int key) const;
        // Throws if the item already holds a key (C# ImmutableDictionary.Add).
        void Add(int item, int key);
        const std::map<int, int>& Items() const { return _keyToValue; }

    private:
        std::map<int, int> _keyToValue;
        std::map<int, std::vector<int>> _valueToKeys;
    };

    // ---- Route.cs
    class Route
    {
    public:
        GraphPtr Graph;
        bool AllNodesVisited = false;
        OneToManyDictionary ItemToKey;
        std::string Log;

        Route(GraphPtr graph, bool allNodesVisited, OneToManyDictionary itemToKey, std::string log)
            : Graph(std::move(graph)), AllNodesVisited(allNodesVisited), ItemToKey(std::move(itemToKey)), Log(std::move(log)) {}

        std::optional<Key> GetItemContents(const Node& item) const;
        std::vector<Node> GetItemsContainingKey(const Key& key) const;   // ascending id
        RouteSolverResult Solve() const;
    };

    // ---- DeadEndInfo.cs: what was stuck when the finder gave up on a subgraph (RouteFinderOptions callback)
    class DeadEndInfo
    {
    public:
        struct StuckEdge
        {
            routing::Edge Edge;
            std::vector<Key> MissingKeys;
        };
        struct KeyShortage
        {
            routing::Key Key;
            int EdgeCount;
            int TotalCopiesNeeded;
            int CompatibleItemCount;
            int SpareCompatibleItemCount;
            bool IsStructurallyImpossible() const { return TotalCopiesNeeded > CompatibleItemCount; }
        };

        int VisitedNodeCount = 0;
        int SpareItemCount = 0;
        int PlacedKeyCount = 0;
        std::vector<StuckEdge> StuckEdges;       // edge order
        std::vector<KeyShortage> KeyShortages;   // key id order (C#: first-seen order)

        std::string ToString() const;
    };

    // ---- RouteFinderException.cs
    class RouteFinderException : public std::runtime_error
    {
    public:
        using std::runtime_error::runtime_error;
    };

    // Not in C#: a softlock check used up RouteFinderOptions::SolverStepBudget without an answer (and the options do
    // not accept such a route). Deterministic: the same graph, seed and budget run out at the same step everywhere.
    class RouteOutOfSteps : public std::runtime_error
    {
    public:
        explicit RouteOutOfSteps(uint64_t steps)
            : std::runtime_error("softlock check out of steps (" + std::to_string(steps) + ")"), Steps(steps) {}
        uint64_t Steps;
    };

    // Not in C#: RouteFinderOptions::Interrupt said stop (the caller's wall-clock cap, a cancel). Never a result: the
    // caller abandons the whole run.
    class RouteInterrupted : public std::runtime_error
    {
    public:
        explicit RouteInterrupted(uint64_t steps)
            : std::runtime_error("softlock check interrupted after " + std::to_string(steps) + " steps"), Steps(steps) {}
        uint64_t Steps;
    };

    // ---- RouteSolver.cs: does every order of using consumable keys lead to every node? (universal semantics: if
    // the player could pick a wrong door first and get stuck, the route is softlockable)
    //
    // Bounded by work, not time (C#: a 5 s CancellationToken, so a slow PC could get another result): every solver
    // step (a TrySolve or Expand round) counts against stepBudget; when it runs out the solver returns OutOfSteps
    // (the C# returned Ok on timeout; RouteFinder decides by RouteFinderOptions::AcceptOutOfSteps). The count is the
    // same on every machine, so is the result. interrupt (optional) is asked with the steps taken so far at the
    // check's start (0) and every 4096 steps; true throws RouteInterrupted (a wall clock never changes a result).
    class RouteSolver
    {
    public:
        // Proving the RE2 test graph's routes safe (330 nodes, 34 keys placed) takes 0.3 to 0.5 million steps, about
        // 1.3 us each on a desktop (i686, -O2); this leaves four times that. Softlockable routes are usually refuted
        // in far fewer steps.
        static constexpr uint64_t DefaultStepBudget = 2000000;

        explicit RouteSolver(uint64_t stepBudget = DefaultStepBudget, const std::function<bool(uint64_t)>* interrupt = nullptr)
            : _stepBudget(stepBudget), _interrupt(interrupt) {}
        static RouteSolver Default() { return RouteSolver(); }

        RouteSolverResult Solve(const Route& route) const { return Solve(route, {}, nullptr); }
        // blockedEdges are not traversed: blocking the unprocessed OneWay/NoReturn exits scopes the solver to the
        // region already routed. stepsUsed (optional) receives the steps taken.
        RouteSolverResult Solve(const Route& route, const std::vector<Edge>& blockedEdges, uint64_t* stepsUsed = nullptr) const;

    private:
        uint64_t _stepBudget;
        const std::function<bool(uint64_t)>* _interrupt;
    };

    // ---- RouteFinderOptions.cs
    struct RouteFinderOptions
    {
        std::optional<int> DebugDepthLimit;                              // throws RouteFinderException when reached
        std::function<void(const DeadEndInfo&)> DebugDeadendCallback;
        // Not in C# (a 5 s timeout there): the softlock solver's work per check. Out of steps, Find throws
        // RouteOutOfSteps; with AcceptOutOfSteps it accepts the route instead, as the C# did on timeout.
        uint64_t SolverStepBudget = RouteSolver::DefaultStepBudget;
        bool AcceptOutOfSteps = false;
        std::function<bool(uint64_t steps)> Interrupt;                           // RouteSolver's interrupt
        std::function<void(uint64_t steps, RouteSolverResult)> OnSolverCheck;   // each softlock check's work and answer
    };

    // ---- RouteFinder.cs
    //
    // Randomness (C#: one System.Random every shuffle pulls from in turn) is per decision here (rng.h), named by
    // stable names (StableName: labels), so a change to one part of the graph leaves the others' draws alone:
    //   which locked door to open next   sorted by Priority(seed, "door", from, to) after the C#'s sort key
    //   which slot a key goes in         the fitting spare slot with the lowest Priority(seed, "slot", key, slot,
    //                                    attempt), attempt = the C#'s retry number 0..9
    //   which one-way exit first         the lowest Priority(seed, "oneway", from, to)
    //   the order of no-return exits     ascending Priority(seed, "noreturn", from, to)
    class RouteFinder
    {
    public:
        explicit RouteFinder(uint64_t seed = 0, RouteFinderOptions options = {})
            : _seed(seed), _options(std::move(options)) {}

        Route Find(GraphPtr input) const;

    private:
        class State;
        struct ChecklistItem;
        class Reach;

        State DoSubgraph(State state, const Node& start, bool fork, int depth) const;
        State Fulfill(State state, int depth) const;
        std::vector<std::vector<Key>> SortEdgesWithRequirements(const State& state) const;
        static State Expand(State state);
        static std::vector<Key> GetRequiredKeys(const State& state, const Edge& edge);
        static std::vector<Key> GetMissingKeys(const State& state, const KeyBag& keys, const Edge& edge);
        std::optional<std::vector<Node>> FindAvailableSlots(const State& state, const std::vector<Key>& keys, int attempt) const;
        State FollowOneWayExits(State state, int depth) const;
        State FollowNoReturnExits(State state, int depth) const;
        static std::pair<State, std::vector<const Edge*>> TakeNextNodes(State state);
        static int GetRemovableKeyCount(const State& state, const Key& key, const Edge& edge);
        static std::vector<Requirement> GetGuaranteedRequirements(const State& state, const Node& root);
        static ChecklistItem GetChecklistItem(const State& state, const Edge& edge);
        bool ValidateState(const State& state) const;
        RouteSolverResult Check(const Route& route) const;   // the softlock solver under the options
        static bool AllKeysPlaced(const Route& route);
        static DeadEndInfo CreateDeadEndInfo(const State& state);
        static bool IsSatisfied(const State& state, const Edge& edge);
        static Route GetRoute(const State& state, bool withLog = true);

        uint64_t _seed;
        RouteFinderOptions _options;
    };
}
