// Port of TestRouteSolving.cs (biorand/common fix-softlock-routes a66445d), same cases and order, plus the step
// budget that replaces the branch's 5 s timeout. All assertions are properties (or hand-placed keys), unchanged.
#include "test.h"

using namespace biorand::routing;
using namespace biorand::routing::test;

// The solver does not falsely report a softlock when edges are created in reverse direction, where node B is the
// destination (not source). The solver must discover these reverse-traversable edges, otherwise it misses rooms,
// items, and keys, causing false softlock detection for consumable keys.
TEST(HandlesReversedTwoWayEdges)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("K0", 1, KeyKind::Consumable);

        auto roomA = builder.Room("ROOM A");
        auto roomB = builder.Room("ROOM B");
        auto roomC = builder.Room("ROOM C");
        auto roomD = builder.Room("ROOM D");
        auto roomE = builder.Room("ROOM E");

        builder.Item("ITEM 1", 1, roomA);
        builder.Item("ITEM 2", 1, roomC);

        builder.Door(roomA, roomB);         // A->B TwoWay
        builder.Door(roomC, roomB);         // C->B TwoWay (B is dest, reversed)
        builder.Door(roomB, roomD, key0);   // B->D requires K0
        builder.Door(roomA, roomE, key0);   // A->E requires K0

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(route.AllNodesVisited, "");
        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
    }
}

// The solver does not falsely report a softlock when consumable keys are discovered sequentially behind locked
// doors, e.g. opening door A reveals keys needed for door B.
TEST(HandlesSequentialConsumableKeys)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto coin = builder.Key("COIN", 1, KeyKind::Consumable);

        auto lobby = builder.Room("LOBBY");
        builder.Item("ITEM 0", 1, lobby);
        builder.Item("ITEM 1", 1, lobby);

        // Door A needs 1 coin; behind it are 2 more coins
        auto roomA = builder.Room("ROOM A");
        builder.Item("ITEM A1", 1, roomA);
        builder.Item("ITEM A2", 1, roomA);
        builder.Door(lobby, roomA, coin);

        // Door B needs 2 coins; behind it is the goal
        auto roomB = builder.Room("ROOM B");
        builder.Door(lobby, roomB, coin, coin);

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(route.AllNodesVisited, "");
        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
    }
}

// The solver uses universal (strict) semantics for consumable-key orderings: if ANY ordering could softlock the
// player, it must report PotentialSoftlock even though a valid ordering also exists.
//
// Start has 1 COIN. Door A (1 coin) dead-ends. Door B (1 coin) leads to a coin refill AND a reusable KEY. Door C
// needs KEY and leads to the goal. B first visits every node; A first wastes the coin.
TEST(ExploresAllConsumableOrderings)
{
    GraphBuilder builder;
    auto coin = builder.Key("COIN", 1, KeyKind::Consumable);
    auto key = builder.Key("KEY", 1, KeyKind::Reusuable);

    auto start = builder.Room("START");
    auto startItem = builder.Item("COIN", 1, start);

    // Door A: dead-end, wastes the coin with no progress
    auto roomA = builder.Room("ROOM A");
    builder.BlockedDoor(start, roomA, coin);

    // Door B: behind it are a coin refill and the reusable KEY
    auto roomB = builder.Room("ROOM B");
    auto coinBItem = builder.Item("COIN B", 1, roomB);
    auto keyItem = builder.Item("KEY ITEM", 1, roomB);
    builder.BlockedDoor(start, roomB, coin);

    // Door C: goal behind the reusable KEY
    auto roomC = builder.Room("ROOM C");
    builder.BlockedDoor(roomB, roomC, key);

    auto graph = builder.ToGraph();

    // Manually place keys: COIN at start, COIN refill in B, KEY in B
    OneToManyDictionary itemToKey;
    itemToKey.Add(startItem.Id, coin.Id);
    itemToKey.Add(coinBItem.Id, coin.Id);
    itemToKey.Add(keyItem.Id, key.Id);

    Route route(graph, true, itemToKey, "");
    auto result = route.Solve();

    ASSERT_TRUE(HasFlag(result, RouteSolverResult::PotentialSoftlock), "Solver should have detected potential softlock");
}

// Scoping the solver to the processed region (by blocking the NoReturn/OneWay edges into not-yet-processed
// subgraphs) avoids the false positive of an unplaced key in a sibling subgraph making its door look impassable.
TEST(ScopingBlocksUnprocessedSubgraphPreventsFalseSoftlock)
{
    GraphBuilder builder;
    auto lockpick = builder.Key("LOCKPICK", 1, KeyKind::Consumable);
    auto keyR = builder.Key("KEYR", 1, KeyKind::Reusuable);

    auto start = builder.Room("START");
    auto startItem = builder.Item("LP", 1, start);

    auto roomA = builder.Room("A");
    builder.Door(start, roomA);

    auto roomB = builder.Room("B");
    auto refillItem = builder.Item("LP REFILL", 1, roomB);
    builder.BlockedDoor(roomA, roomB, lockpick);

    // Sibling subgraph G1, reached via NoReturn; its door needs an unplaced reusable key.
    auto roomC = builder.Room("C");
    auto roomD = builder.Room("D");
    auto noReturnEdge = builder.NoReturn(roomA, roomC);
    builder.BlockedDoor(roomC, roomD, keyR);

    auto graph = builder.ToGraph();

    // Place lockpick (G0); leave KEYR unplaced (G1 not processed).
    OneToManyDictionary itemToKey;
    itemToKey.Add(startItem.Id, lockpick.Id);
    itemToKey.Add(refillItem.Id, lockpick.Id);
    Route route(graph, true, itemToKey, "");

    // Unscoped: solver enters G1, can't open the KEYR door -> softlock.
    auto unscoped = RouteSolver::Default().Solve(route);
    ASSERT_TRUE(HasFlag(unscoped, RouteSolverResult::PotentialSoftlock), "Unscoped solver should report a (false) softlock");

    // Scoped: block the NoReturn into G1; G0 alone is safe.
    auto scoped = RouteSolver::Default().Solve(route, {noReturnEdge});
    ASSERT_EQ(RouteSolverResult::Ok, scoped, "");
}

// A safe multi-subgraph (NoReturn) graph with consumables must still be generated successfully.
TEST(GeneratesSafeMultiSubgraphConsumableRoute)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto lockpick = builder.Key("LOCKPICK", 1, KeyKind::Consumable);
        auto keyR = builder.Key("KEYR", 1, KeyKind::Reusuable);

        auto start = builder.Room("START");
        builder.Item("SLOT S", 1, start);

        auto roomA = builder.Room("A");
        builder.Door(start, roomA);

        auto roomB = builder.Room("B");
        builder.Item("SLOT B", 1, roomB);
        builder.BlockedDoor(roomA, roomB, lockpick);

        // Second subgraph behind a NoReturn, with its own safe door.
        auto roomC = builder.Room("C");
        builder.Item("SLOT C", 1, roomC);
        auto roomD = builder.Room("D");
        builder.NoReturn(roomA, roomC);
        builder.BlockedDoor(roomC, roomD, keyR);

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(route.AllNodesVisited, "seed " + std::to_string(i) + ": expected completed route.\nLog:\n" + route.Log);
        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
    }
}

// The RE9 lockpick<->wristband softlock pattern: a reusable wristband placed behind a consumable lockpick door
// while a lockpick is placed behind the wristband door, with only enough freely-accessible lockpicks to open some
// of the lockpick doors. The universal solver must flag it; the corrected placement is safe.
TEST(LockpickWristbandCycleDetectedAndCorrectionSafe)
{
    GraphBuilder builder;
    auto lockpick = builder.Key("LOCKPICK", 1, KeyKind::Consumable);
    auto wrist = builder.Key("WRISTBAND", 1, KeyKind::Reusuable);

    auto start = builder.Room("START");
    auto lpStart1 = builder.Item("LP S1", 1, start);
    auto lpStart2 = builder.Item("LP S2", 1, start);
    auto lpStart3 = builder.Item("LP S3", 1, start);

    // Three lockpick doors from start: balcony (productive), and two dead-ends.
    auto balcony = builder.Room("BALCONY");
    auto wristItem = builder.Item("WRIST ITEM", 1, balcony);
    builder.BlockedDoor(start, balcony, lockpick);

    auto east = builder.Room("EAST");
    builder.Item("JUNK E", 1, east);
    builder.BlockedDoor(start, east, lockpick);

    auto bath = builder.Room("BATH");
    builder.Item("JUNK B", 1, bath);
    builder.BlockedDoor(start, bath, lockpick);

    // Behind the wristband door: a slot for a 3rd lockpick.
    auto wristRoom = builder.Room("WRIST ROOM");
    auto lpWrist = builder.Item("LP W", 1, wristRoom);
    builder.BlockedDoor(balcony, wristRoom, wrist);

    auto graph = builder.ToGraph();

    // Bad placement: 3rd lockpick behind the wristband door. Only 2 lockpicks are freely reachable, so wasting
    // them on the dead-end doors softlocks.
    OneToManyDictionary bad;
    bad.Add(lpStart1.Id, lockpick.Id);
    bad.Add(lpStart2.Id, lockpick.Id);
    bad.Add(lpWrist.Id, lockpick.Id);
    bad.Add(wristItem.Id, wrist.Id);
    Route badRoute(graph, true, bad, "");
    ASSERT_TRUE(HasFlag(badRoute.Solve(), RouteSolverResult::PotentialSoftlock), "Bad lockpick/wristband placement should be flagged as softlock");

    // Corrected placement: 3 free lockpicks for 3 doors, safe regardless of order.
    OneToManyDictionary good;
    good.Add(lpStart1.Id, lockpick.Id);
    good.Add(lpStart2.Id, lockpick.Id);
    good.Add(lpStart3.Id, lockpick.Id);
    good.Add(wristItem.Id, wrist.Id);
    Route goodRoute(graph, true, good, "");
    ASSERT_EQ(RouteSolverResult::Ok, goodRoute.Solve(), "");
}

// Not in C#: the step budget (the branch had a 5 s timeout). `doors` coin doors off the start, each opening one
// room, and `coins` coins at the start. With a coin per door every order of opening them must be proved (the cache
// makes that one visit per subset of opened doors: where the budget bites on big graphs); one coin short, the
// first order tried is refuted at once. The step counts are part of the contract (the same on every machine).
static Route ManyCoinDoors(int doors, int coins)
{
    GraphBuilder builder;
    auto coin = builder.Key("COIN", 1, KeyKind::Consumable);
    auto start = builder.Room("START");
    std::vector<Node> slots;
    for (int i = 0; i < doors; i++)
    {
        auto room = builder.Room("ROOM " + std::to_string(i));
        slots.push_back(builder.Item("SLOT " + std::to_string(i), 1, start));
        builder.Item("PRIZE " + std::to_string(i), 1, room);
        builder.BlockedDoor(start, room, coin);
    }
    OneToManyDictionary itemToKey;
    for (int i = 0; i < coins; i++)
        itemToKey.Add(slots[i].Id, coin.Id);
    return Route(builder.ToGraph(), true, itemToKey, "");
}

TEST(SolverStepBudget)
{
    // Safe: every order works; proving it visits each subset of opened doors once (the cache).
    auto safe = ManyCoinDoors(8, 8);
    uint64_t steps = 0;
    ASSERT_EQ(RouteSolverResult::Ok, RouteSolver().Solve(safe, {}, &steps), "");
    ASSERT_EQ(3331u, steps, "the step count is part of the determinism contract");

    // The same with too small a budget: no answer (the C# accepted it on timeout), the budget used up.
    ASSERT_EQ(RouteSolverResult::OutOfSteps, RouteSolver(100).Solve(safe, {}, &steps), "");
    ASSERT_EQ(100u, steps, "");

    // The interrupt: asked at the start and every 4096 steps with the steps so far; true stops the check, whatever
    // the budget. Not asked again once it said stop.
    std::vector<uint64_t> asked;
    std::function<bool(uint64_t)> stopAt = [&](uint64_t s) {
        asked.push_back(s);
        return s >= 4096;
    };
    bool interrupted = false;
    try
    {
        RouteSolver(1000000, &stopAt).Solve(ManyCoinDoors(14, 14), {}, &steps);
    }
    catch (const RouteInterrupted& e)
    {
        interrupted = e.Steps == 4096;
    }
    ASSERT_TRUE(interrupted, "");
    ASSERT_TRUE(asked == std::vector<uint64_t>({0, 4096}), "");
    std::function<bool(uint64_t)> never = [](uint64_t) { return false; };
    ASSERT_EQ(RouteSolverResult::Ok, RouteSolver(RouteSolver::DefaultStepBudget, &never).Solve(safe, {}, &steps), "");
    ASSERT_EQ(3331u, steps, "an interrupt that never stops changes nothing");

    // Unsafe: one coin short, refuted within a small budget.
    auto unsafe = ManyCoinDoors(8, 7);
    ASSERT_TRUE(HasFlag(RouteSolver(100).Solve(unsafe, {}, &steps), RouteSolverResult::PotentialSoftlock), "");
    ASSERT_EQ(32u, steps, "");
}
