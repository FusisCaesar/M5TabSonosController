#include "../src/catalog_parse.h"

#include <cassert>
#include <cstdio>

using namespace svc;

int main() {
    assert(catalog::searchQuery(0, "") == "year:1960-2026");
    assert(catalog::searchQuery(1980, "rock") == "year:1980-1989 genre:rock");
    assert(catalog::searchQuery(2020, "hip hop") == "year:2020-2026 genre:\"hip hop\"");
    assert(!catalog::validId("abc?offset=20"));
    assert(catalog::label("12345678901234567890123456éZ") == "12345678901234567890123456é");
    assert(catalog::label("123456789012345678901234567🎵") == "123456789012345678901234567");
    assert(catalog::label("123456789012345678901234é song", true) == "123456789012345678901234...");

    bool more = false;
    std::vector<Playlist> lists;
    assert(catalog::playlistPage(R"({"items":[null,{"id":"P1","name":"Mix"},{"name":"No ID"}],
                                      "next":"page2"})", lists, more));
    assert(more && lists.size() == 1 && lists[0].id == "P1" && lists[0].name == "Mix");

    std::vector<Track> songs;
    const char* search = R"({"tracks":{"next":"page2","items":[
        {"id":"t1","name":"Once","type":"track","duration_ms":40000,
         "artists":[{"name":"First","id":"a1"},{"name":"Second","id":"a2"}],
         "album":{"name":"Record","release_date":"1989-02-01","images":[
             {"width":640,"url":"https://large"},{"width":300,"url":"http://unsafe"},
             {"width":320,"url":"https://medium"},{"width":64,"url":"https://tiny"}]}}
    ]}})";
    assert(catalog::trackPage(search, false, 1980, songs, more));
    assert(more && songs.size() == 1);
    assert(songs[0].year == 1989 && songs[0].title == "Once" && songs[0].album == "Record");
    assert(songs[0].artist == "First" && songs[0].artistId == "a1" && songs[0].cover == "https://medium");
    assert(catalog::trackPage(search, false, 1980, songs, more) && songs.size() == 1);

    const char* playlist = R"({"next":null,"items":[null,{"item":null},
        {"item":{"id":"t2","name":"Two","artists":[{"name":"A"}],"album":{"name":"B","release_date":"1980"}}},
        {"track":{"id":"t3","name":"Three","artists":[{"name":"C"}],"album":{"name":"D","release_date":"1990-01"}}}
    ]})";
    assert(catalog::trackPage(playlist, true, 1980, songs, more));
    assert(!more && songs.size() == 2 && songs[1].id == "t2");
    assert(catalog::trackPage(playlist, true, 0, songs, more));
    assert(songs.size() == 3 && songs[2].id == "t3" && songs[2].year == 1990);

    for (const char* extra : {R"("type":"episode")", R"("is_local":true)", R"("is_playable":false)",
                              R"("available_markets":[])", R"("restrictions":{"reason":"market"})",
                              R"("duration_ms":39999)"}) {
        std::string json = R"({"items":[{"item":{"id":"t4","name":"Skip","artists":[{"name":"A"}],
                            "album":{"name":"B","release_date":"1976"},)";
        json += extra;
        json += "}}]}";
        assert(catalog::trackPage(json.c_str(), true, 0, songs, more) && songs.size() == 3);
    }
    assert(!catalog::releaseYear("") && !catalog::releaseYear("19x0") && !catalog::releaseYear("1999oops"));
    assert(!catalog::trackPage(R"({"tracks":{}})", false, 0, songs, more));
    assert(!catalog::trackPage("{", true, 0, songs, more));
    songs.clear();
    songs.resize(29);
    assert(catalog::trackPage(playlist, true, 0, songs, more));
    assert(songs.size() == 30 && songs.back().id == "t2");
    puts("Spotify catalog fixtures passed");
}
