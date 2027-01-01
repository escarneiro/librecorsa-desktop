#include "app/entry_list.hpp"

#include <doctest/doctest.h>

#include <string>

using lcd::EntryList;
using Entry = EntryList::Entry;

TEST_CASE("entry list: a driver is known however the name was typed") {
    EntryList list;
    list.set("  Ana   LIMA ", {.number = "07", .team = "Blue"});
    CHECK(list.of("ana lima") == Entry{.number = "07", .team = "Blue"});
    // Of full width
    CHECK(list.of("\uFF21na Lima").number == "07");
    CHECK(list.of("Ana Lim") == Entry{});
    CHECK(list.size() == 1);
    list.set("Ana Lima", {.number = "8", .team = {}});
    CHECK(list.size() == 1);
    CHECK(list.of("Ana Lima") == Entry{.number = "8", .team = {}});
    // Nothing takes it away, and so does what is no number
    list.set("Ana Lima", {.number = "1234", .team = " "});
    CHECK(list.size() == 0);
    list.set("   ", {.number = "1", .team = {}});
    CHECK(list.size() == 0);
}

TEST_CASE("entry list: what was written is read again") {
    EntryList list;
    const std::string longest = "A driver with a name of more than thirty-two letters";
    list.set("Bob", {.number = "7", .team = "Söder & Co"});
    list.set(longest, {.number = {}, .team = "Red"});
    const EntryList again = EntryList::read(list.write());
    CHECK(again.size() == 2);
    CHECK(again.of("bob") == Entry{.number = "7", .team = "Söder & Co"});
    CHECK(again.of(longest).team == "Red");
    CHECK(again.write() == list.write());
}

TEST_CASE("entry list: the web version's is read, and nothing worse") {
    const EntryList web = EntryList::read(
        R"({"format":"librecorsa-entries/1","entries":[{"name":"Cara","number":12},{"name":"Dan","number":"#5","team":4},{"number":"3"},7,null,{"name":"Eve"}]})");
    CHECK(web.size() == 2);
    CHECK(web.of("cara").number == "12");
    CHECK(web.of("Dan") == Entry{.number = "5", .team = {}});
    for (const char* bad : {"", "[]", "{", R"({"entries":[{"name":"A","number":"1"}]})",
                            R"({"format":"librecorsa-entries/2","entries":[{"name":"A","number":"1"}]})",
                            R"({"format":"librecorsa-entries/1","entries":{"name":"A"}})"})
        CHECK(EntryList::read(bad).size() == 0);
}

TEST_CASE("entry list: the oldest make room") {
    EntryList list;
    for (int i = 0; i < 300; i++)
        list.set("Driver " + std::to_string(i), {.number = "1", .team = {}});
    // Changed, it is no more the oldest
    list.set("Driver 0", {.number = "2", .team = {}});
    list.set("One more", {.number = "3", .team = {}});
    CHECK(list.size() == 300);
    CHECK(list.of("Driver 0").number == "2");
    CHECK(list.of("Driver 1") == Entry{});
    CHECK(list.of("Driver 2").number == "1");
}
