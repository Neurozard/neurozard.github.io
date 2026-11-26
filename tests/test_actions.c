#include "core/action.h"
#include "test.h"

TEST(action_index_layout, "R-31") {
    CHECK_EQ_INT(ACT_PLAY_COUNT, 74);
    CHECK_EQ_INT(ACT_TRUMP_COUNT, 5);
    CHECK_EQ_INT(ACT_PASS_COUNT, 67);
    CHECK_EQ_INT(ACT_CLOUD_COUNT, 2);
    CHECK_EQ_INT(ACT_BID_COUNT, 21);
    CHECK_EQ_INT(NUM_ACTIONS, 74 + 5 + 67 + 2 + 21);
    CHECK_EQ_INT(ACT_TRUMP_BASE, ACT_PLAY_BASE + ACT_PLAY_COUNT);
    CHECK_EQ_INT(ACT_PASS_BASE, ACT_TRUMP_BASE + ACT_TRUMP_COUNT);
    CHECK_EQ_INT(ACT_CLOUD_BASE, ACT_PASS_BASE + ACT_PASS_COUNT);
    CHECK_EQ_INT(ACT_BID_BASE, ACT_CLOUD_BASE + ACT_CLOUD_COUNT);
    CHECK_EQ_INT(ACT_BID_BASE + ACT_BID_COUNT, NUM_ACTIONS);
}

TEST(action_index_bijective, "R-31") {
    for (int i = 0; i < NUM_ACTIONS; i++) {
        Action a = action_from_index(i);
        CHECK(a.type != ACT_NONE);
        CHECK_EQ_INT(action_to_index(a), i);
    }
    CHECK_EQ_INT(action_from_index(-1).type, ACT_NONE);
    CHECK_EQ_INT(action_from_index(NUM_ACTIONS).type, ACT_NONE);
}

TEST(action_index_examples, "R-31") {
    /* 0–63: Karten-ID, 64–67 Jongleur×Farbe, 68–71 Wolke×Farbe, 72–73 Gestaltwandler×Seite. */
    CHECK_EQ_INT(action_to_index(act_play(0, 0)), 0);
    CHECK_EQ_INT(action_to_index(act_play(CARD_DRAGON, 0)), 60);
    CHECK_EQ_INT(action_to_index(act_play(CARD_JUGGLER, SUIT_BLUE)), 64);
    CHECK_EQ_INT(action_to_index(act_play(CARD_JUGGLER, SUIT_YELLOW)), 67);
    CHECK_EQ_INT(action_to_index(act_play(CARD_CLOUD, SUIT_BLUE)), 68);
    CHECK_EQ_INT(action_to_index(act_play(CARD_CLOUD, SUIT_YELLOW)), 71);
    CHECK_EQ_INT(action_to_index(act_play(CARD_SHAPESHIFTER, GW_AS_WIZARD)), 72);
    CHECK_EQ_INT(action_to_index(act_play(CARD_SHAPESHIFTER, GW_AS_JESTER)), 73);
    CHECK_EQ_INT(action_to_index(act_trump(SUIT_BLUE)), 74);
    CHECK_EQ_INT(action_to_index(act_trump(TRUMP_ARG_NONE)), 78);
    CHECK_EQ_INT(action_to_index(act_pass(0)), 79);
    CHECK_EQ_INT(action_to_index(act_pass(CARD_SHAPESHIFTER)), 145);
    CHECK_EQ_INT(action_to_index(act_cloud(1)), 146);
    CHECK_EQ_INT(action_to_index(act_cloud(-1)), 147);
    CHECK_EQ_INT(action_to_index(act_bid(0)), 148);
    CHECK_EQ_INT(action_to_index(act_bid(20)), 168);
}

TEST(action_invalid_rejected, "R-31") {
    CHECK_EQ_INT(action_to_index(act_play(CARD_JUGGLER, 4)), -1);
    CHECK_EQ_INT(action_to_index(act_play(CARD_SHAPESHIFTER, 2)), -1);
    CHECK_EQ_INT(action_to_index(act_play(67, 0)), -1);
    CHECK_EQ_INT(action_to_index(act_trump(5)), -1);
    CHECK_EQ_INT(action_to_index(act_pass(67)), -1);
    CHECK_EQ_INT(action_to_index(act_cloud(0)), -1);
    CHECK_EQ_INT(action_to_index(act_bid(21)), -1);
    CHECK_EQ_INT(action_to_index(act_bid(-1)), -1);
    Action none = {ACT_NONE, CARD_NONE, 0};
    CHECK_EQ_INT(action_to_index(none), -1);
}

TEST(action_canonical_form, "N-03") {
    CHECK_EQ_INT(action_canonical(act_play(54, 3)).card, CARD_WIZARD_FIRST);
    CHECK_EQ_INT(action_canonical(act_play(54, 3)).arg, 0);
    CHECK_EQ_INT(action_canonical(act_play(59, 0)).card, CARD_JESTER_FIRST);
    CHECK_EQ_INT(action_canonical(act_pass(53)).card, CARD_WIZARD_FIRST);
    CHECK(action_equal(action_canonical(act_play(CARD_JUGGLER, 2)), act_play(CARD_JUGGLER, 2)));
}

int main(void) {
    RUN(action_index_layout);
    RUN(action_index_bijective);
    RUN(action_index_examples);
    RUN(action_invalid_rejected);
    RUN(action_canonical_form);
    return test_report();
}
