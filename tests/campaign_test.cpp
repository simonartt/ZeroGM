#include "campaign.h"
#include "i18n.h"
#include "temp_dir.h"

#include <doctest/doctest.h>

#include <fstream>

using namespace model::campaign;
using services::DataStore;
using services::Random;

namespace {

constexpr Millis kNow = 1764612000000;   // 2025-12-01 18:00 UTC

Campaign sample(Random& random) {
    Campaign campaign;
    campaign.id = "sunken-crown-0001";
    campaign.name = "The Sunken Crown";
    auto& order = campaign.add(EntryType::Faction, "The Grey Order", kNow, random);
    order.set_field("goal", "Recover the crown");
    order.tags = {"religious", "secretive"};
    const auto order_id = order.id;

    auto& town = campaign.add(EntryType::Location, "Greyhaven", kNow, random);
    town.set_field("kind", "port town");
    const auto town_id = town.id;

    auto& aldo = campaign.add(EntryType::Npc, "Brother Aldo", kNow, random);
    aldo.set_field("role", "priest");
    aldo.set_field("faction", order_id);
    aldo.set_field("location", town_id);
    aldo.notes = "Knows the way to the vault.\n# not a heading\nOwes money to [[Old Tom]].";
    aldo.tags = {"ally"};

    campaign.add(EntryType::Npc, "Old Tom", kNow, random).set_field("role", "fisherman");
    return campaign;
}

} // namespace

TEST_CASE("entry types have names and parse back") {
    for (const auto type : all_types()) {
        CHECK(parse_type(type_id(type)) == type);
        CHECK(parse_type(type_plural(type)) == type);
        CHECK(parse_type(type_name(type)) == type);
        CHECK_FALSE(fields_for(type).empty());
    }
    CHECK(parse_type("npcs") == EntryType::Npc);
    CHECK_FALSE(parse_type("monster").has_value());
    REQUIRE(find_field(EntryType::Npc, "faction"));
    CHECK(find_field(EntryType::Npc, "faction")->kind == FieldKind::Link);
}

TEST_CASE("tags, mentions and slugs") {
    CHECK(parse_tags(" #ally, noble;; Ally , ") == std::vector<std::string>{"ally", "noble"});
    CHECK(join_tags({"a", "b"}) == "a, b");
    CHECK(mentions("see [[Old Tom]] and [[ old tom ]] or [[Greyhaven]] [[broken") ==
          std::vector<std::string>{"Old Tom", "Greyhaven"});
    CHECK(slugify("The Grey Order!") == "the-grey-order");
    CHECK(slugify("  --  ") == "");
}

TEST_CASE("adding, finding and sorting entries") {
    Random random(7);
    auto campaign = sample(random);
    CHECK(campaign.size() == 4);
    CHECK(campaign.count(EntryType::Npc) == 2);
    const auto npcs = campaign.of_type(EntryType::Npc);
    REQUIRE(npcs.size() == 2);
    CHECK(npcs[0]->name == "Brother Aldo");
    CHECK(npcs[1]->name == "Old Tom");
    CHECK(npcs[0]->id.rfind("npc-", 0) == 0);
    CHECK(campaign.find_by_name("old TOM") == npcs[1]);
    CHECK(campaign.field_display(*npcs[0], "faction") == "The Grey Order");
    CHECK(campaign.field_display(*npcs[0], "role") == "priest");
}

TEST_CASE("links in both directions, including mentions") {
    Random random(7);
    auto campaign = sample(random);
    const auto* aldo = campaign.find_by_name("Brother Aldo");
    const auto* order = campaign.find_by_name("The Grey Order");
    const auto* tom = campaign.find_by_name("Old Tom");

    const auto out = campaign.links_of(aldo->id);
    REQUIRE(out.size() == 3);
    CHECK(out[0].label == "Location");
    CHECK(out[1].label == "Faction");
    CHECK(out[1].entry == order);
    CHECK(out[2].label == "Mentioned");
    CHECK(out[2].entry == tom);

    const auto in = campaign.links_of(order->id);
    REQUIRE(in.size() == 1);
    CHECK(in[0].incoming);
    CHECK(in[0].entry == aldo);

    const auto tom_links = campaign.links_of(tom->id);
    REQUIRE(tom_links.size() == 1);
    CHECK(tom_links[0].label == "Mentions it");

    CHECK(campaign.add_link(tom->id, order->id));
    CHECK_FALSE(campaign.add_link(order->id, tom->id));   // already linked the other way
    CHECK(campaign.links_of(order->id).size() == 2);
    CHECK(campaign.remove_link(order->id, tom->id));
    CHECK(campaign.links_of(order->id).size() == 1);
}

TEST_CASE("removing an entry keeps the name in fields that linked to it") {
    Random random(7);
    auto campaign = sample(random);
    const auto order_id = campaign.find_by_name("The Grey Order")->id;
    const auto aldo_id = campaign.find_by_name("Brother Aldo")->id;
    campaign.add_link(aldo_id, order_id);
    CHECK(campaign.remove(order_id));
    const auto* aldo = campaign.find(aldo_id);
    CHECK(aldo->field("faction") == "The Grey Order");
    CHECK(aldo->links.empty());
    CHECK_FALSE(campaign.remove(order_id));
}

TEST_CASE("sessions are numbered and log timestamped lines") {
    Random random(7);
    Campaign campaign;
    CHECK(campaign.running_session() == nullptr);
    auto& first = campaign.log("Party meets Aldo", kNow, random);
    CHECK(first.name == "Session 1");
    CHECK(first.field("date") == format_date(kNow));
    REQUIRE(first.log.size() == 1);
    CHECK(first.log[0].time == kNow);
    campaign.log("Fight at the docks", kNow + 60000, random);
    CHECK(campaign.running_session()->log.size() == 2);
    campaign.end_session();
    CHECK(campaign.running_session() == nullptr);
    auto& second = campaign.start_session(kNow + 86400000, random);
    CHECK(second.session_number() == 2);
    const auto sessions = campaign.of_type(EntryType::Session);
    REQUIRE(sessions.size() == 2);
    CHECK(sessions[0]->name == "Session 2");   // newest first
}

TEST_CASE("search matches names, fields, tags, notes and logs") {
    Random random(7);
    auto campaign = sample(random);
    campaign.log("Tom stole the vault key", kNow, random);

    auto hits = campaign.search("aldo");
    REQUIRE(hits.size() == 1);
    CHECK(hits[0].where == "Name");

    hits = campaign.search("vault");
    REQUIRE(hits.size() == 2);
    CHECK(hits[0].score == hits[1].score);

    hits = campaign.search("#ally");
    REQUIRE(hits.size() == 1);
    CHECK(hits[0].entry->name == "Brother Aldo");
    CHECK(hits[0].where == "Tag");

    hits = campaign.search("grey order");
    REQUIRE_FALSE(hits.empty());
    CHECK(hits[0].entry->name == "The Grey Order");
    // Aldo matches through his faction field.
    bool found_aldo = false;
    for (const auto& hit : hits) {
        if (hit.entry->name == "Brother Aldo") {
            found_aldo = true;
            CHECK(hit.where == "Faction");
        }
    }
    CHECK(found_aldo);

    CHECK(campaign.search("aldo dragon").empty());
    CHECK(campaign.search("   ").empty());
}

TEST_CASE("JSON round trip") {
    Random random(7);
    auto campaign = sample(random);
    campaign.log("A note", kNow, random);
    std::vector<std::string> warnings;
    const auto copy = Campaign::from_json(campaign.to_json(), &warnings);
    CHECK(warnings.empty());
    CHECK(copy.to_json() == campaign.to_json());
    CHECK(copy.running_session() != nullptr);
}

TEST_CASE("JSON loading skips bad entries") {
    services::Json json = {
        {"name", "Bad"},
        {"entries",
         {{{"id", "npc-1"}, {"type", "npc"}, {"name", "A"}, {"links", {"npc-404"}}},
          {{"id", "npc-1"}, {"type", "npc"}, {"name", "Again"}},
          {{"id", "x-1"}, {"type", "dragon"}, {"name", "B"}},
          42}},
    };
    std::vector<std::string> warnings;
    const auto campaign = Campaign::from_json(json, &warnings);
    CHECK(campaign.size() == 1);
    CHECK(warnings.size() == 3);
    CHECK(campaign.entries()[0].links.empty());
}

TEST_CASE("Markdown round trip keeps fields, links, tags, notes and logs") {
    Random random(7);
    auto campaign = sample(random);
    const auto tom_id = campaign.find_by_name("Old Tom")->id;
    const auto order_id = campaign.find_by_name("The Grey Order")->id;
    campaign.add_link(tom_id, order_id);
    campaign.log("Arrived in Greyhaven", kNow, random);
    campaign.find(tom_id)->set_field("custom thing", "kept");

    const auto markdown = to_markdown(campaign);
    CHECK(markdown.find("# The Sunken Crown") == 0);
    CHECK(markdown.find("- Faction: [[The Grey Order]]") != std::string::npos);
    CHECK(markdown.find("\\# not a heading") != std::string::npos);

    std::string error;
    const auto back = from_markdown(markdown, &error);
    REQUIRE_MESSAGE(back.has_value(), error);
    CHECK(back->id == campaign.id);
    CHECK(back->name == campaign.name);
    CHECK(back->size() == campaign.size());

    const auto* aldo = back->find_by_name("Brother Aldo");
    REQUIRE(aldo);
    CHECK(aldo->id == campaign.find_by_name("Brother Aldo")->id);
    CHECK(aldo->field("faction") == order_id);
    CHECK(aldo->field("role") == "priest");
    CHECK(aldo->tags == std::vector<std::string>{"ally"});
    CHECK(aldo->notes == campaign.find_by_name("Brother Aldo")->notes);

    const auto* tom = back->find(tom_id);
    REQUIRE(tom);
    CHECK(tom->links == std::vector<std::string>{order_id});
    CHECK(tom->field("custom thing") == "kept");

    const auto sessions = back->of_type(EntryType::Session);
    REQUIRE(sessions.size() == 1);
    REQUIRE(sessions[0]->log.size() == 1);
    CHECK(sessions[0]->log[0].text == "Arrived in Greyhaven");
    CHECK(format_clock(sessions[0]->log[0].time) == format_clock(kNow));
}

TEST_CASE("Markdown written by hand imports") {
    const std::string text =
        "# Hand made\n"
        "\n"
        "## NPCs\n"
        "### Mara\n"
        "- Role: guard captain\n"
        "- Faction: [[City Watch]]\n"
        "- Tags: #law, tough\n"
        "\n"
        "Gruff but fair.\n"
        "\n"
        "## Factions\n"
        "### City Watch\n"
        "Keeps the peace.\n"
        "### Ghosts\n"
        "- Location: [[Nowhere]]\n";
    std::string error;
    const auto campaign = from_markdown(text, &error);
    REQUIRE_MESSAGE(campaign.has_value(), error);
    CHECK(campaign->name == "Hand made");
    REQUIRE(campaign->size() == 3);
    const auto* mara = campaign->find_by_name("Mara");
    const auto* watch = campaign->find_by_name("City Watch");
    REQUIRE(mara);
    REQUIRE(watch);
    CHECK(mara->field("faction") == watch->id);
    CHECK(mara->tags == std::vector<std::string>{"law", "tough"});
    CHECK(mara->notes == "Gruff but fair.");
    CHECK(watch->notes == "Keeps the peace.");
    // An unknown label is kept as an extra field.
    CHECK(campaign->find_by_name("Ghosts")->field("Location") == "[[Nowhere]]");

    CHECK_FALSE(from_markdown("just some text", &error).has_value());
}

TEST_CASE("store: create, list, current, delete to the deleted folder") {
    TempDir dir;
    DataStore data(dir.path());
    CampaignStore store(data);
    Random random(3);

    auto first = store.open_current(kNow, random);
    CHECK(first.name == i18n::tr("My campaign"));
    CHECK(store.current_id() == first.id);

    auto second = store.create("Second Wind", kNow + 1, random);
    CHECK(second.id.rfind("second-wind-", 0) == 0);
    second.add(EntryType::Npc, "Someone", kNow, random);
    REQUIRE(store.save(second, kNow + 2));

    auto all = store.list();
    REQUIRE(all.size() == 2);
    // The list order depends on the names, which are localised now: look each
    // campaign up instead of relying on the sort order.
    const auto mine = std::find_if(all.begin(), all.end(), [](const auto& summary) {
        return summary.name == i18n::tr("My campaign");
    });
    const auto other = std::find_if(all.begin(), all.end(), [](const auto& summary) {
        return summary.name == "Second Wind";
    });
    REQUIRE(mine != all.end());
    REQUIRE(other != all.end());
    CHECK(other->entries == 1);

    store.set_current(second.id);
    CHECK(store.open_current(kNow, random).name == "Second Wind");

    REQUIRE(store.remove(second.id));
    CHECK(store.list().size() == 1);
    CHECK(std::filesystem::exists(dir.path() / "campaigns" / "deleted" / (second.id + ".json")));
    CHECK(store.current_id().empty());
    CHECK(store.open_current(kNow, random).id == first.id);
}

TEST_CASE("store: other tools add entries and log lines") {
    TempDir dir;
    DataStore data(dir.path());
    CampaignStore store(data);
    Random random(3);

    Entry npc;
    npc.type = EntryType::Npc;
    npc.name = "Generated Gus";
    npc.set_field("role", "baker");
    std::string campaign_name;
    const auto id = store.add_to_current(npc, kNow, random, &campaign_name);
    REQUIRE(id.has_value());
    CHECK(campaign_name == i18n::tr("My campaign"));

    const auto session = store.log_to_current("Rolled: a storm", kNow, random);
    REQUIRE(session.has_value());
    CHECK(*session == "Session 1");

    auto campaign = store.open_current(kNow, random);
    CHECK(campaign.find(*id)->field("role") == "baker");
    REQUIRE(campaign.running_session());
    CHECK(campaign.running_session()->log.back().text == "Rolled: a storm");
}

TEST_CASE("store: export and import") {
    TempDir dir;
    DataStore data(dir.path());
    CampaignStore store(data);
    Random random(3);
    auto campaign = sample(random);

    std::string error;
    const auto md = store.export_markdown(campaign, &error);
    REQUIRE_MESSAGE(md.has_value(), error);
    CHECK(md->filename() == "the-sunken-crown.md");
    const auto json = store.export_json(campaign, &error);
    REQUIRE(json.has_value());

    CHECK(store.import_files().empty());
    std::filesystem::create_directories(store.import_folder());
    std::filesystem::copy_file(*md, store.import_folder() / "a.md");
    std::filesystem::copy_file(*json, store.import_folder() / "b.json");
    std::ofstream(store.import_folder() / "c.txt") << "ignored";
    const auto files = store.import_files();
    REQUIRE(files.size() == 2);
    CHECK(files[0].label == "a.md");

    for (const auto& file : files) {
        const auto imported = store.read_import(file.path, &error);
        REQUIRE_MESSAGE(imported.has_value(), error);
        CHECK(imported->name == "The Sunken Crown");
        CHECK(imported->size() == 4);
    }
}
