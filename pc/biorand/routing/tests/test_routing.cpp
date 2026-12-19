// Port of test/IntelOrca.Biohazard.BioRand.Tests/TestRouting.cs (biorand/common main 72cbfc2 + fix-softlock-routes;
// the branch moved SolverHandlesReversedTwoWayEdges and SolverHandlesSequentialConsumableKeys to
// TestRouteSolving.cs). Same cases, same order. Every assertion here is a property that holds for any seed (the C#
// draws unseeded or loops over seeds 0..99), so the new RNG keeps them all unchanged.
#include "test.h"

using namespace biorand::routing;
using namespace biorand::routing::test;

// Tests an OR gate, i.e. two entrances to a room.
TEST(AltWaysInSameRoom)
{
    DependencyGraphBuilder builder;
    auto room0 = builder.AndGate("ROOM 0");
    auto room1 = builder.AndGate("ROOM 1", room0);
    auto room2 = builder.AndGate("ROOM 2", room0);
    builder.OrGate("ROOM 3", room1, room2);
    auto route = builder.GenerateRoute();
    ASSERT_TRUE(route.AllNodesVisited, "");
}

// A simple 3 room map with items and keys.
TEST(Basic)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");

        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto item0b = builder.Item(1, "ITEM 0.B", room0);

        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        auto item1a = builder.Item(1, "ITEM 1.A", room1);

        builder.AndGate("ROOM 2", room1, key1);
        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a, item0b});
        AssertKeyOnce(route, key1, {item0a, item0b, item1a});
        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
    }
}

// A door that can only be opened from one side.
TEST(BlockedDoor)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);
        auto key1 = builder.Key("KEY 1", 1);
        auto room0 = builder.Room("ROOM 0");
        auto room1 = builder.Room("ROOM 1");
        auto room2 = builder.Room("ROOM 2");
        auto room3 = builder.Room("ROOM 3");
        auto item1 = builder.Item("ITEM 1", 1, room1);
        auto item2 = builder.Item("ITEM 2", 1, room2);
        builder.BlockedDoor(room0, room1, key0);
        builder.BlockedDoor(room1, room2);
        builder.Door(room1, room3, key1);
        builder.Door(room2, room0);
        auto route = builder.GenerateRoute(i);
        AssertKeyOnce(route, key0, {item2});
        AssertKeyOnce(route, key1, {item1});
        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
    }
}

TEST(KeyBehindKey)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto item0b = builder.Item(1, "ITEM 0.B", room0);
        auto item0c = builder.Item(1, "ITEM 0.C", room0, key0);
        builder.AndGate("ROOM 1", room0, key0, key1);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a, item0b});
        AssertKeyOnce(route, key1, {item0a, item0b, item0c});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// An edge case where the keys must be placed in a certain order, otherwise we run out of accessible item nodes
// for all the keys.
TEST(KeyOrderMatters)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto item0b = builder.Item(1, "ITEM 0.B", room0, key0);
        builder.AndGate("ROOM 1", room0, key0, key1);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a});
        AssertKeyOnce(route, key1, {item0b});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Test that when we fulfill a key, we don't add its edges to the next list. This prevents cases where we place
// keys prematurely before we require them.
TEST(NoKey)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto key2 = builder.ReusuableKey(1, "KEY 2");
        auto room0 = builder.AndGate("ROOM 0");
        builder.Item(1, "ITEM 0.A", room0);
        builder.Item(1, "ITEM 0.B", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        auto room2 = builder.AndGate("ROOM 2", room1, key1);
        builder.AndGate("ROOM 3", room2, key0, key2);
        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(!route.AllNodesVisited, "");
    }
}

// Tests a map with two segments where a key must be placed in both segments to prevent softlock if player does
// not collect key in first segment.
TEST(EnsureKeyPlacedAgain)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        builder.AndGate("ROOM 1", room0, key0);
        auto room2 = builder.NoReturn("ROOM 2", room0);
        auto item2a = builder.Item(1, "ITEM 2.A", room2);
        builder.AndGate("ROOM 3", room2, key0);

        auto route = builder.GenerateRoute(i);

        AssertItem(route, item0a, {key0});
        AssertItem(route, item2a, {key0});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a map with two segments where a key only needs to be placed once as the key is required to get to the
// second segment.
TEST(EnsureKeyNotPlacedAgain)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto room1 = builder.NoReturn("ROOM 1", room0, key0);
        auto item1a = builder.Item(1, "ITEM 1.A", room1);
        builder.AndGate("ROOM 2", room1, key0);

        auto route = builder.GenerateRoute(i);

        AssertItem(route, item0a, {key0});
        AssertItemNotFulfilled(route, item1a);
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a map with two segments where a key to get another key only needs to be placed once.
TEST(EnsureNestedKeysNotPlacedAgain)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;
        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto room1 = builder.AndGate("ROOM 1", room0);
        auto item1a = builder.Item(1, "ITEM 1.A", room1, key0);
        auto room2 = builder.NoReturn("ROOM 2", room1, key1);
        builder.Item(1, "ITEM 2.A", room2);
        builder.Item(1, "ITEM 2.B", room2);
        auto room3 = builder.AndGate("ROOM 3", room2, key0);
        builder.AndGate("ROOM 4", room3, key1);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a});
        AssertKeyOnce(route, key1, {item1a});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a map with two segments where k1 needs to be placed again because there are two paths leading to k0.
TEST(EnsureSemiNestedKeys)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;
        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key1);
        auto item1a = builder.Item(1, "ITEM 1.A", room1);
        auto room2 = builder.OrGate("ROOM 2", room0, room1);
        auto room3 = builder.NoReturn("ROOM 3", room2, key0);
        auto room3a = builder.Item(1, "ITEM 3.A", room3);
        auto room3b = builder.Item(1, "ITEM 3.B", room3);
        builder.AndGate("ROOM 5", room3, key0, key1);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a, item1a});
        AssertKeyQuantity(route, key1, 2);
        AssertItem(route, room3a, {key1, std::nullopt});
        AssertItem(route, room3b, {key1, std::nullopt});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a map with two segments where k1 needs to be placed again because there are two paths leading to k0.
TEST(EnsureKeyToRequiredNodeNotPlacedAgain)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;
        auto key0 = builder.ReusuableKey(1, "KEY 0");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto room1 = builder.AndGate("ROOM 1", room0);
        auto room2 = builder.AndGate("ROOM 2", room1, key0);
        auto room3 = builder.NoReturn("ROOM 3", room1, room2);
        builder.Item(1, "ITEM 3.A", room3);
        builder.AndGate("ROOM 4", room3, key0);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0a});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a simple map with a one way edge.
TEST(BasicOneWay)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto room0 = builder.Room("ROOM 0");
        auto room1 = builder.Room("ROOM 1");
        auto room2 = builder.Room("ROOM 2");
        builder.Door(room0, room1);
        builder.Door(room1, room2);
        builder.OneWay(room0, room2);

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests a map with a mini segment which can go back to main segment.
TEST(MiniSegment)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);
        auto key1 = builder.Key("KEY 1", 1);

        auto room1 = builder.Room("ROOM 1");
        auto room2 = builder.Room("ROOM 2");
        auto room3 = builder.Room("ROOM 3");
        auto room4 = builder.Room("ROOM 4");
        auto room5 = builder.Room("ROOM 5");
        auto room6 = builder.Room("ROOM 6");

        auto item2 = builder.Item("Item 2", 1, room2);
        auto item3 = builder.Item("Item 3", 1, room3);

        builder.Door(room1, room2);
        builder.Door(room2, room5);
        builder.Door(room3, room4, key1);
        builder.Door(room3, room6, key0);
        builder.BlockedDoor(room4, room5);
        builder.OneWay(room1, room3);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key0, {item2});
        AssertKeyOnce(route, key1, {item3});
    }
}

// CircularSegments: [Fact(Skip = "Failing")] in the C#; not ported.

// Tests a map with a mini segment which you do once then never return to.
TEST(SingleTimeMiniSegment)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);
        auto key1 = builder.Key("KEY 1", 1);

        auto room0 = builder.Room("ROOM 0");
        auto room1 = builder.Room("ROOM 1");
        auto room2 = builder.Room("ROOM 2");
        auto room3 = builder.Room("ROOM 3");
        auto room4 = builder.Room("ROOM 4");
        auto room5 = builder.Room("ROOM 5");

        auto item0 = builder.Item("ITEM 0", 1, room0);
        auto item2 = builder.Item("ITEM 2", 1, room2);
        builder.Item("ITEM 3", 1, room3, key1);

        builder.Door(room0, room1);
        builder.Door(room1, room4);
        builder.Door(room4, room5, key0);
        builder.OneWay(room1, room2);
        builder.Door(room2, room3);
        builder.NoReturn(room3, room4);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key0, {item0});
        AssertKeyOnce(route, key1, {item2});
    }
}

// Tests a one way edge into a segment whose way back needs a room only reached through a door in that segment.
// The fork must not take the room as already visited, whatever order the rooms were created in, or the key for
// that door can be skipped or placed behind it.
static void OneWay_LoopBackNeedingARoomPastTheFork(bool forkRoomsFirst)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);

        auto room0 = builder.Room("ROOM 0");
        Node room1, room2, room3;
        if (forkRoomsFirst)
        {
            room2 = builder.Room("ROOM 2");
            room3 = builder.Room("ROOM 3");
            room1 = builder.Room("ROOM 1");
        }
        else
        {
            room1 = builder.Room("ROOM 1");
            room2 = builder.Room("ROOM 2");
            room3 = builder.Room("ROOM 3");
        }
        auto room4 = builder.Room("ROOM 4");
        auto room5 = builder.Room("ROOM 5");

        builder.Item("ITEM 0", 1, room0);
        auto item4 = builder.Item("ITEM 4", 1, room4);
        builder.Item("ITEM 5", 1, room0, room5);

        builder.Door(room0, room1);
        builder.OneWay(room1, room2);
        builder.Door(room2, room3, room5);
        builder.Door(room3, room1);
        builder.Door(room2, room4);
        builder.Door(room4, room5, key0);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        AssertKeyOnce(route, key0, {item4});
    }
}
TEST(OneWay_LoopBackNeedingARoomPastTheFork_false) { OneWay_LoopBackNeedingARoomPastTheFork(false); }
TEST(OneWay_LoopBackNeedingARoomPastTheFork_true) { OneWay_LoopBackNeedingARoomPastTheFork(true); }

// Tests a one way edge with a second way in that needs a room only reachable after the fork. That way in cannot
// be taken first, so the room the first way needs is still guaranteed in the fork.
static void OneWay_SecondWayInOnlyOpenAfterTheFork(bool forkRoomFirst)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);

        auto room0 = builder.Room("ROOM 0");
        Node room1 = forkRoomFirst ? builder.Room("ROOM 1") : Node();
        auto room2 = builder.Room("ROOM 2");
        auto room3 = builder.Room("ROOM 3");
        auto room4 = builder.Room("ROOM 4");
        auto room5 = builder.Room("ROOM 5");
        if (!forkRoomFirst)
            room1 = builder.Room("ROOM 1");
        auto room6 = builder.Room("ROOM 6");

        auto item5 = builder.Item("ITEM 5", 1, room5);

        builder.Door(room0, room2);
        builder.Door(room2, room4);
        builder.OneWay(room2, room1, room4);
        builder.Door(room2, room3, room5);
        builder.OneWay(room3, room1);
        builder.BlockedDoor(room1, room5, room4);
        builder.Door(room5, room3);
        builder.BlockedDoor(room5, room6, key0);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        AssertKeyOnce(route, key0, {item5});
    }
}
TEST(OneWay_SecondWayInOnlyOpenAfterTheFork_false) { OneWay_SecondWayInOnlyOpenAfterTheFork(false); }
TEST(OneWay_SecondWayInOnlyOpenAfterTheFork_true) { OneWay_SecondWayInOnlyOpenAfterTheFork(true); }

// Tests a fork room with two ways in that both guarantee a room, without both naming it: one way requires it, the
// other passes through it ("mixed"), or the two require different rooms that each require it ("transitive"). In
// "keyGated" the second way in needs a key whose only slot is past the fork, so the first way in, which requires
// the room, is the only way to arrive first.
static void OneWay_RoomGuaranteedByEveryWayIn(const std::string& variant)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);

        auto roomS = builder.Room("S");
        auto roomR = builder.Room("R");
        auto roomF = builder.Room("F");
        auto roomP = builder.Room("P");
        auto roomQ = builder.Room("Q");
        auto roomG = builder.Room("G");
        auto roomX = builder.Room("X");
        auto item = builder.Item("ITEM", 1, roomG);

        builder.Door(roomS, roomR);
        if (variant == "keyGated")
        {
            builder.BlockedDoor(roomS, roomP);
            builder.BlockedDoor(roomP, roomQ, key0);
        }
        else
        {
            builder.BlockedDoor(roomR, roomP);
            builder.BlockedDoor(roomP, roomQ);
        }
        if (variant == "transitive")
        {
            auto roomA = builder.Room("A");
            auto roomZ = builder.Room("Z");
            builder.Door(roomS, roomA, roomR);
            builder.Door(roomS, roomZ, roomR);
            builder.OneWay(roomP, roomF, roomA);
            builder.OneWay(roomQ, roomF, roomZ);
        }
        else
        {
            builder.OneWay(roomP, roomF, roomR);
            builder.OneWay(roomQ, roomF);
        }
        builder.BlockedDoor(roomF, roomG, roomR);
        builder.BlockedDoor(roomG, roomX, key0);
        builder.BlockedDoor(roomX, roomP);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        AssertKeyOnce(route, key0, {item});
    }
}
TEST(OneWay_RoomGuaranteedByEveryWayIn_mixed) { OneWay_RoomGuaranteedByEveryWayIn("mixed"); }
TEST(OneWay_RoomGuaranteedByEveryWayIn_transitive) { OneWay_RoomGuaranteedByEveryWayIn("transitive"); }
TEST(OneWay_RoomGuaranteedByEveryWayIn_keyGated) { OneWay_RoomGuaranteedByEveryWayIn("keyGated"); }

// Tests a fork that must walk back into a room it has already passed through, R, to get home. The only slot for
// the key is past the fork, and the door back to R needs that key.
TEST(OneWay_ReturnThroughARoomPassedBeforeTheFork)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key = builder.Key("K", 1);

        auto roomS = builder.Room("S");
        auto roomR = builder.Room("R");
        auto roomP = builder.Room("P");
        auto roomF = builder.Room("F");
        auto roomX = builder.Room("X");
        auto item = builder.Item("I", 1, roomF);

        builder.Door(roomS, roomR);
        builder.Door(roomR, roomP);
        builder.OneWay(roomP, roomF);
        builder.BlockedDoor(roomF, roomR, key);
        builder.Door(roomS, roomX, roomR, key);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key, {item});
    }
}

// Tests a no return edge that requires an item holding a reusable key. The key is picked up with the item, so it
// must be carried past the no return edge.
TEST(NoReturn_RequiredItemCarriesItsKey)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key = builder.Key("K", 1);

        auto roomS = builder.Room("S");
        auto roomT = builder.Room("T");
        auto roomF = builder.Room("F");
        auto roomZ = builder.Room("Z");
        auto item = builder.Item("I", 1, roomS);

        builder.Door(roomS, roomT, key);
        builder.NoReturn(roomS, roomF, item);
        builder.BlockedDoor(roomF, roomZ, key);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key, {item});
    }
}

// Tests a fork whose only key is placed behind a room, R. Another empty slot could hold the key, but the key has
// only one copy and it is already placed, so the fork can count on R.
TEST(OneWay_PlacedKeyHasNoSecondCopy)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto keyK = builder.Key("K", 1);
        auto keyG = builder.Key("G", 2);

        auto roomS = builder.Room("S");
        auto roomR = builder.Room("R");
        auto roomF = builder.Room("F");
        auto roomZ = builder.Room("Z");
        auto itemI = builder.Item("I", 1, roomS, roomR);
        builder.Item("I2", 1, roomS, keyG);
        auto itemI3 = builder.Item("I3", 2, roomS);

        builder.Door(roomS, roomR);
        builder.OneWay(roomS, roomF, keyK);
        builder.BlockedDoor(roomF, roomZ, roomR);
        builder.BlockedDoor(roomZ, roomS);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, keyK, {itemI});
        AssertKeyOnce(route, keyG, {itemI3});
    }
}

// Tests a fork whose way in and way on both require the start room.
TEST(OneWay_ForkRequiresTheStartRoom)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto roomS = builder.Room("S");
        auto roomF = builder.Room("F");
        auto roomZ = builder.Room("Z");

        builder.OneWay(roomS, roomF, roomS);
        builder.Door(roomF, roomZ, roomS);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// Tests forks that require the start room, where losing that guarantee makes the second fork place a key the
// first fork already placed.
TEST(OneWay_StartRoomGuaranteeKeepsKeyPlacedOnce)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key = builder.Key("K");

        auto roomS = builder.Room("S");
        auto roomA = builder.Room("A");
        auto roomDirect = builder.Room("Direct");
        auto roomKeyed = builder.Room("Keyed");
        auto itemLocked = builder.Item("Locked", roomDirect, key);
        builder.Item("Before", roomA);
        builder.Item("After", roomDirect);

        builder.OneWay(roomS, roomA, roomS);
        builder.OneWay(roomA, roomDirect, roomS);
        builder.OneWay(roomA, roomKeyed, key);
        builder.OneWay(roomKeyed, roomDirect);
        builder.BlockedDoor(roomDirect, roomS, itemLocked);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyQuantity(route, key, 1);
    }
}

// Tests a fork with a door back to a room before it that needs an item the fork cannot count on. That door is not
// work left to do, so the no return exit is still followed.
TEST(NoReturn_ExitPastAReturnDoorThatStaysShut)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key = builder.Key("K");

        auto roomS = builder.Room("S");
        auto roomA = builder.Room("A");
        auto roomF = builder.Room("F");
        auto roomExit = builder.Room("Exit");
        auto itemI = builder.Item("I", roomA);
        auto itemSlot = builder.Item("Slot", roomF);

        builder.Door(roomS, roomA);
        builder.OneWay(roomS, roomF, roomA);
        builder.BlockedDoor(roomF, roomA, itemI);
        builder.NoReturn(roomF, roomExit, key);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key, {itemSlot});
    }
}

// Tests no return edges that lead round in a cycle to the start room. Once past them, the start room is behind
// the player and is not explored again.
TEST(NoReturn_CycleBackToTheStartRoom)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key = builder.Key("K", 1);

        auto room0 = builder.Room("R0");
        auto room1 = builder.Room("R1");
        auto room2 = builder.Room("R2");
        auto item0 = builder.Item("I0", 3, room2, room0);
        auto item1 = builder.Item("I1", 3, room2);

        builder.Door(room0, room2);
        builder.NoReturn(room1, room0);
        builder.NoReturn(room2, room1, item0, key);

        auto route = builder.GenerateRoute(i);

        ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), "");
        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key, {item0, item1});
    }
}

// Graphs found by fuzzing against main, mostly with no return edges that lead back into rooms already passed. The
// first three route on main; the last two do not, but must still finish.
static GraphBuilder CreateFuzzedGraph(const std::string& name)
{
    GraphBuilder b;
    if (name == "Fuzz8734")
    {
        auto r0 = b.Room("R0");
        auto r1 = b.Room("R1");
        auto r2 = b.Room("R2");
        auto r3 = b.Room("R3");
        auto r4 = b.Room("R4");
        auto k0 = b.Key("K0", 1);
        auto k1 = b.Key("K1", 1);
        auto i0 = b.Item("I0", 1, r1, r4);
        b.Item("I1", 3, r1);
        b.Item("I2", 2, r2);
        b.Item("I3", 1, r0);
        b.Item("I4", 2, r1);
        b.Door(r1, r3);
        b.Door(r1, r4, k0);
        b.OneWay(r1, r0, k1, k0);
        b.Door(r2, r0);
        b.NoReturn(r4, r0, i0);
        b.OneWay(r2, r1, r0, k1);
    }
    else if (name == "Fuzz10594")
    {
        auto r0 = b.Room("R0");
        auto r1 = b.Room("R1");
        auto r2 = b.Room("R2");
        auto r3 = b.Room("R3");
        auto k0 = b.Key("K0", 1);
        b.Item("I0", 2, r2);
        b.Item("I1", 3, r2);
        b.Item("I2", 2, r1);
        b.Item("I3", 1, r1);
        b.Item("I4", 2, r1);
        auto i5 = b.Item("I5", 3, r1);
        b.BlockedDoor(r0, r3);
        b.Door(r3, r2);
        b.OneWay(r3, r1, r2, k0);
        b.NoReturn(r1, r2, k0);
        b.BlockedDoor(r1, r0, r1, i5);
    }
    else if (name == "Fuzz10620")
    {
        auto r0 = b.Room("R0");
        auto r1 = b.Room("R1");
        auto r2 = b.Room("R2");
        auto r3 = b.Room("R3");
        auto r4 = b.Room("R4");
        auto r5 = b.Room("R5");
        auto r6 = b.Room("R6");
        auto k0 = b.Key("K0", 2);
        b.Key("K1", 1);
        b.Key("K2", 1);
        auto i0 = b.Item("I0", 3, r2);
        b.BlockedDoor(r2, r4, r3);
        b.Door(r0, r3, r2);
        b.OneWay(r5, r0);
        b.NoReturn(r4, r6, r5, r1);
        b.Door(r6, r0, k0, i0);
        b.Door(r2, r0);
        b.OneWay(r3, r5, k0, r0);
    }
    else if (name == "Fuzz2268")
    {
        auto r0 = b.Room("R0");
        auto r1 = b.Room("R1");
        auto r2 = b.Room("R2");
        auto r3 = b.Room("R3");
        auto r4 = b.Room("R4");
        auto k0 = b.Key("K0", 1);
        auto i0 = b.Item("I0", 1, r2);
        b.Door(r2, r3);
        b.OneWay(r3, r1, k0);
        b.Door(r0, r2);
        b.NoReturn(r1, r2);
        b.NoReturn(r4, r3, i0);
        b.OneWay(r1, r4);
        b.OneWay(r3, r0, i0, r4);
    }
    else if (name == "Fuzz19538")
    {
        auto r0 = b.Room("R0");
        auto r1 = b.Room("R1");
        auto r2 = b.Room("R2");
        auto r3 = b.Room("R3");
        auto r4 = b.Room("R4");
        auto r5 = b.Room("R5");
        auto r6 = b.Room("R6");
        b.Key("K0", 1);
        auto k1 = b.Key("K1", 2);
        auto i0 = b.Item("I0", 2, r0);
        auto i1 = b.Item("I1", 2, r6);
        b.Item("I2", 1, r0);
        b.Item("I3", 3, r6, i1);
        b.Door(r5, r1, i0);
        b.Door(r0, r4);
        b.NoReturn(r1, r6, r3, k1);
        b.OneWay(r4, r3, k1);
        b.Door(r0, r6, i0);
        b.OneWay(r1, r2, k1);
        b.Door(r5, r3);
        b.OneWay(r2, r4);
    }
    return b;
}

static void NoReturn_FuzzedGraphs(const std::string& name, bool routes)
{
    for (int i = 0; i < Retries; i++)
    {
        auto route = CreateFuzzedGraph(name).GenerateRoute(i);
        if (routes)
        {
            ASSERT_EQ(RouteSolverResult::Ok, route.Solve(), name);
            ASSERT_TRUE(route.AllNodesVisited, name);
        }
    }
}
TEST(NoReturn_FuzzedGraphs_Fuzz8734) { NoReturn_FuzzedGraphs("Fuzz8734", true); }
TEST(NoReturn_FuzzedGraphs_Fuzz10594) { NoReturn_FuzzedGraphs("Fuzz10594", true); }
TEST(NoReturn_FuzzedGraphs_Fuzz10620) { NoReturn_FuzzedGraphs("Fuzz10620", true); }
TEST(NoReturn_FuzzedGraphs_Fuzz2268) { NoReturn_FuzzedGraphs("Fuzz2268", false); }
TEST(NoReturn_FuzzedGraphs_Fuzz19538) { NoReturn_FuzzedGraphs("Fuzz19538", false); }

// Tests a one way edge, where a key might be placed again, due to a door requiring it in new area.
TEST(OneWay_KeyNotPlacedTwice)
{
    for (int i = 0; i < Retries; i++)
    {
        GraphBuilder builder;
        auto key0 = builder.Key("KEY 0", 1);
        auto key1 = builder.Key("KEY 1", 1);
        auto key2 = builder.Key("KEY 2", 1);

        auto room0 = builder.Room("ROOM 0");
        auto room1 = builder.Room("ROOM 1");
        auto room2 = builder.Room("ROOM 2");
        auto room3 = builder.Room("ROOM 3");
        auto room4 = builder.Room("ROOM 4");
        auto room5 = builder.Room("ROOM 5");

        auto item0 = builder.Item("ITEM 0", 1, room0);
        auto item1 = builder.Item("ITEM 1", 1, room1);
        auto item2 = builder.Item("ITEM 2", 1, room2);
        auto item4 = builder.Item("ITEM 4", 1, room4);

        builder.Door(room0, room1);
        builder.OneWay(room1, room2, key1);
        builder.Door(room1, room5, key0);
        builder.Door(room2, room4);
        builder.BlockedDoor(room4, room1, key2);
        builder.Door(room2, room3, key0);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key0, {item0, item1, item2, item4});
    }
}

TEST(SingleUseKey_DoorAfterDoor)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ConsumableKey(1, "KEY 0");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0 = builder.Item(1, "ITEM 0", room0);
    auto room1 = builder.AndGate("ROOM 1", room0, key0);
    auto item1 = builder.Item(1, "ITEM 1", room1);
    builder.AndGate("ROOM 2", room1, key0);

    auto route = builder.GenerateRoute();

    AssertItem(route, item0, {key0});
    AssertItem(route, item1, {key0});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(SingleUseKey_TwoDoors)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ConsumableKey(1, "KEY 0");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0 = builder.Item(1, "ITEM 0", room0);
    auto item1 = builder.Item(1, "ITEM 1", room0);
    builder.AndGate("ROOM 1", room0, key0);
    builder.AndGate("ROOM 2", room0, key0);

    auto route = builder.GenerateRoute();

    AssertItem(route, item0, {key0});
    AssertItem(route, item1, {key0});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(SingleUseKey_TwoDoors_NoPossibleSoftlock)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ConsumableKey(1, "KEY 0");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0A", room0);
        auto item0b = builder.Item(1, "ITEM 0B", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        auto item1 = builder.Item(1, "ITEM 1", room1);
        builder.AndGate("ROOM 2", room0, key0);

        auto route = builder.GenerateRoute(i);

        AssertItem(route, item0a, {key0});
        AssertItem(route, item0b, {key0});
        AssertItemNotFulfilled(route, item1);
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

TEST(SingleUseKey_RouteOrderMatters)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ConsumableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0 = builder.Item(1, "ITEM 0", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key1);
        builder.AndGate("ROOM 2", room1, key0);
        auto room3 = builder.AndGate("ROOM 3", room0, key0);
        auto item3a = builder.Item(1, "ITEM 3.A", room3);
        auto item3b = builder.Item(1, "ITEM 3.B", room3);

        auto route = builder.GenerateRoute(i);

        AssertItem(route, item0, {key0});
        AssertKeyOnce(route, key1, {item3a, item3b});
        AssertKeyQuantity(route, key0, 2);
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

TEST(SingleUseKey_RouteOrderMatters_Flexible)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ConsumableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto room0 = builder.AndGate("ROOM 0");
        auto item0a = builder.Item(1, "ITEM 0.A", room0);
        auto item0b = builder.Item(1, "ITEM 0.B", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key1);
        builder.AndGate("ROOM 2", room1, key0);
        auto room3 = builder.AndGate("ROOM 3", room0, key0);
        auto item3a = builder.Item(1, "ITEM 3.A", room3);
        auto item3b = builder.Item(1, "ITEM 3.B", room3);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key1, {item0a, item0b, item3a, item3b});
    }
}

TEST(SingleUseKey_TwoOneWayDoors)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ConsumableKey(1, "KEY 0");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0 = builder.Item(1, "ITEM 0", room0);
    auto item1 = builder.Item(1, "ITEM 1", room0);
    builder.OneWay("ROOM 1", room0, key0);
    builder.OneWay("ROOM 2", room0, key0);

    auto route = builder.GenerateRoute();

    AssertItem(route, item0, {key0});
    AssertItem(route, item1, {key0});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(SingleUseKey_TwoKeyDoor)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ConsumableKey(1, "KEY 0");
    auto key1 = builder.ReusuableKey(2, "KEY 1");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0 = builder.Item(1, "ITEM 0", room0);
    auto room1 = builder.AndGate("ROOM 1", room0, key0);
    auto item1a = builder.Item(1, "ITEM 1A", room1);
    auto item1b = builder.Item(2, "ITEM 1B", room1);
    builder.AndGate("ROOM 2", room0, key0, key1);
    auto route = builder.GenerateRoute();

    AssertItem(route, item0, {key0});
    AssertItem(route, item1a, {key0});
    AssertItem(route, item1b, {key1});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(SingleUseKey_KeyOrderMatters)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.ConsumableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto key2 = builder.ReusuableKey(1, "KEY 2");
        auto room0 = builder.AndGate("ROOM 0");
        builder.Item(1, "ITEM 0.A", room0);
        builder.Item(1, "ITEM 0.B", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        builder.Item(1, "ITEM 1.A", room1);
        auto room2 = builder.AndGate("ROOM 2", room0, key1);
        builder.Item(1, "ITEM 2.A", room2);
        auto room3 = builder.AndGate("ROOM 3", room2, key2);
        builder.AndGate("ROOM 4", room3, key0);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

// An edge case which failed due to over backtracking as route validation was being called before all keys were
// placed after expanding.
TEST(SingleUseKey_ValidationEdgeCase)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ConsumableKey(1, "KEY 0");
    auto key1 = builder.ReusuableKey(1, "KEY 1");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0 = builder.Item(1, "ITEM 0", room0);
    auto item1 = builder.Item(1, "ITEM 1", room0);
    auto item2 = builder.Item(1, "ITEM 2", room0);
    builder.AndGate("ROOM 1", room0, key0);
    auto room2 = builder.AndGate("ROOM 2", room0, key1);
    builder.AndGate("ROOM 3", room2, key0);

    auto graph = builder.Build();
    RouteFinderOptions options;
    options.DebugDeadendCallback = [](const DeadEndInfo& info) {
        Fail("No deadend should have been reached: " + info.ToString(), __FILE__, __LINE__);
    };
    auto route = graph->GenerateRoute(0, options);

    AssertItem(route, item0, {key0, key1});
    AssertItem(route, item1, {key0, key1});
    AssertItem(route, item2, {key0, key1});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(Key2xRequired)
{
    DependencyGraphBuilder builder;

    auto key0 = builder.ReusuableKey(1, "KEY 0");
    auto room0 = builder.AndGate("ROOM 0");
    auto item0a = builder.Item(1, "ITEM 0.A", room0);
    auto item0b = builder.Item(1, "ITEM 0.B", room0);
    builder.AndGate("ROOM 1", room0, key0, key0);

    auto route = builder.GenerateRoute();

    AssertItem(route, item0a, {key0});
    AssertItem(route, item0b, {key0});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(TwoRoutes)
{
    GraphBuilder builder;

    auto keyTop = builder.Key("KEY TOP", 1);
    auto keyBottom = builder.Key("KEY BOTTOM", 1);
    auto keyEnd = builder.Key("KEY END", 1);

    auto roomStart = builder.Room("ROOM START");
    auto roomTop1 = builder.Room("ROOM TOP 1");
    auto roomTop2 = builder.Room("ROOM TOP 2");
    auto roomBottom1 = builder.Room("ROOM BOTTOM 1");
    auto roomBottom2 = builder.Room("ROOM BOTTOM 2");
    auto roomMerge = builder.Room("ROOM MERGE");
    auto roomEnd = builder.Room("ROOM END");

    auto itemTop1 = builder.Item("ITEM TOP 1", 1, roomTop1);
    auto itemBottom1 = builder.Item("ITEM BOTTOM 1", 1, roomBottom1);
    auto itemMerge = builder.Item("ITEM MERGE", 1, roomMerge);

    builder.NoReturn(roomStart, roomTop1);
    builder.NoReturn(roomStart, roomBottom1);
    builder.BlockedDoor(roomTop1, roomTop2, keyTop);
    builder.Door(roomTop2, roomMerge);
    builder.BlockedDoor(roomBottom1, roomBottom2, keyBottom);
    builder.Door(roomBottom2, roomMerge);
    builder.Door(roomMerge, roomEnd, keyEnd);

    auto route = builder.GenerateRoute();

    AssertItem(route, itemTop1, {keyTop});
    AssertItem(route, itemBottom1, {keyBottom});
    AssertItem(route, itemMerge, {keyEnd});
    ASSERT_TRUE(route.AllNodesVisited, "");
}

TEST(Removable_SingleKeyRequired)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.RemovableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 1");

        auto room0 = builder.AndGate("ROOM 0");
        auto item0 = builder.Item(1, "ITEM 0", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        auto item1 = builder.Item(1, "ITEM 1", room1);
        auto room2 = builder.AndGate("ROOM 2", room0, key0);
        auto item2 = builder.Item(1, "ITEM 1", room2);
        builder.AndGate("ROOM 2", room2, key1);

        auto route = builder.GenerateRoute(i);

        AssertKeyOnce(route, key0, {item0});
        AssertKeyOnce(route, key1, {item1, item2});
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}

TEST(Removable_MultipleKeysRequired)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.RemovableKey(1, "KEY 0");

        auto room0 = builder.AndGate("ROOM 0");
        auto item0 = builder.Item(1, "ITEM 0", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        builder.Item(1, "ITEM 1", room1);
        auto room2 = builder.AndGate("ROOM 2", room1, key0);
        builder.Item(1, "ITEM 2", room2);
        builder.AndGate("ROOM 3", room2, key0);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertItem(route, item0, {key0});
        AssertKeyQuantity(route, key0, 3);
    }
}

TEST(Removable_MultipleKeysRequiredOnce)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key0 = builder.RemovableKey(1, "KEY 0");
        auto key1 = builder.ReusuableKey(1, "KEY 0");

        auto room0 = builder.AndGate("ROOM 0");
        auto item0 = builder.Item(1, "ITEM 0", room0);
        auto room1 = builder.AndGate("ROOM 1", room0, key0);
        auto item1 = builder.Item(1, "ITEM 1", room1);
        auto room2 = builder.AndGate("ROOM 2", room0, key0);
        auto item2 = builder.Item(1, "ITEM 2", room2);
        builder.AndGate("ROOM 3", room1, key0);
        auto room4 = builder.AndGate("ROOM 4", room2, key0);
        builder.AndGate("ROOM 5", room4, key1);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key1, {item1, item2});
        AssertItem(route, item0, {key0});
        AssertItem(route, item1, {key0, key1});
        AssertItem(route, item2, {key0, key1});
        AssertKeyQuantity(route, key0, 2);
    }
}

// Tests that keys only get placed in items with a group mask that fits the key's mask.
TEST(KeysRestrictedToZones)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;

        auto key1 = builder.ReusuableKey(1, "KEY 1");
        auto key2 = builder.ReusuableKey(2, "KEY 2");
        auto key3 = builder.ReusuableKey(3, "KEY 3");

        auto room0 = builder.AndGate("ROOM 0");
        auto room1 = builder.AndGate("ROOM 3", room0, key1);
        auto room2 = builder.AndGate("ROOM 4", room0, key2);
        auto room3 = builder.AndGate("ROOM 5", room0, key3);
        builder.OrGate("ROOM 6", room1, room2, room3);

        auto item1 = builder.Item(1, "ITEM 1", room0);
        auto item2 = builder.Item(2, "ITEM 2", room0);
        auto item3 = builder.Item(3, "ITEM 3", room0);
        auto item7 = builder.Item(7, "ITEM 7", room0);

        auto route = builder.GenerateRoute(i);

        ASSERT_TRUE(route.AllNodesVisited, "");
        AssertKeyOnce(route, key1, {item1, item3, item7});
        AssertKeyOnce(route, key2, {item2, item3, item7});
        AssertKeyOnce(route, key3, {item3, item7});
    }
}

TEST(RequiresNonExistantRoom)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;
        auto room0 = builder.AndGate("ROOM 0");
        auto room1 = builder.AndGate("ROOM 1");
        builder.AndGate("ROOM 2", room0, room1);

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(!route.AllNodesVisited, "");
    }
}

TEST(RequiresRoomPreviousSegment)
{
    for (int i = 0; i < Retries; i++)
    {
        DependencyGraphBuilder builder;
        auto room0 = builder.AndGate("ROOM 0");
        auto room1 = builder.AndGate("ROOM 1", room0);
        auto room2 = builder.NoReturn("ROOM 2", room0, room1);
        builder.AndGate("ROOM 3", room2, room1);

        auto route = builder.GenerateRoute(i);
        ASSERT_TRUE(route.AllNodesVisited, "");
    }
}
