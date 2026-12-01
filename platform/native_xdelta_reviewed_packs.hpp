#pragma once

// Metadata only, selected by the SHA-256 of the whole player-supplied patch.
// The LRG2Pancho Relic event start in ALL.BIN writes three laps (0x70ec).
// Its per-course lap override at 0x5950 only changes the untimed Tizi row.
inline constexpr char kLrg2Patch[] = "52a420e582fc44786210ae65817d7105c7d881c2f0b4387cebde2dce86064526";
inline constexpr char kLrg2OlderDescriptor[] = "cfacae362159c856c0d3efb79f119489cb6c8de33df5e072acb8285c4d9e323a";
inline constexpr char kLrg2Descriptor[] = R"ctrpack(
{
  "descriptor_version": 1,
  "patch_sha256": "52a420e582fc44786210ae65817d7105c7d881c2f0b4387cebde2dce86064526",
  "pack_title": "LRG2Pancho custom adventure",
  "pack_author": "Lolothesamurai and PanchoPew",
  "tracks": {
    "1": {
      "title": "Snowy Valley",
      "track_key": "snowy-valley",
      "relic_targets": {
        "sapphire": 81600,
        "gold": 62400,
        "platinum": 51840
      },
      "laps": 3
    },
    "9": {
      "title": "Mario Circuit 1",
      "track_key": "mario-circuit-1",
      "relic_targets": {
        "sapphire": 70080,
        "gold": 57600,
        "platinum": 48000
      },
      "laps": 3
    },
    "17": {
      "title": "Sid's House",
      "track_key": "sids-house",
      "relic_targets": {
        "sapphire": 86400,
        "gold": 48000,
        "platinum": 36480
      },
      "laps": 3
    },
    "25": {
      "title": "Chasqui Rally",
      "track_key": "chasqui-rally",
      "relic_targets": {
        "sapphire": 70080,
        "gold": 49920,
        "platinum": 36480
      },
      "laps": 3
    },
    "33": {
      "title": "Diwali",
      "track_key": "diwali",
      "relic_targets": {
        "sapphire": 75840,
        "gold": 62400,
        "platinum": 51840
      },
      "laps": 3
    },
    "41": {
      "title": "Toasty Terrace",
      "track_key": "toasty-terrace",
      "relic_targets": {
        "sapphire": 83520,
        "gold": 67200,
        "platinum": 62400
      },
      "laps": 3
    },
    "49": {
      "title": "Ancient Lake",
      "track_key": "ancient-lake",
      "relic_targets": {
        "sapphire": 40320,
        "gold": 23040,
        "platinum": 13440
      },
      "laps": 3
    },
    "57": {
      "title": "Neonstadion",
      "track_key": "neonstadion",
      "relic_targets": {
        "sapphire": 139200,
        "gold": 115200,
        "platinum": 107520
      },
      "laps": 3
    },
    "65": {
      "title": "Pepsi City",
      "track_key": "pepsi-city",
      "relic_targets": {
        "sapphire": 86400,
        "gold": 69120,
        "platinum": 43200
      },
      "laps": 3
    },
    "73": {
      "title": "Big Forest",
      "track_key": "big-forest",
      "relic_targets": {
        "sapphire": 71040,
        "gold": 52800,
        "platinum": 41280
      },
      "laps": 3
    },
    "81": {
      "title": "Country Speedway",
      "track_key": "country-speedway",
      "relic_targets": {
        "sapphire": 67200,
        "gold": 44160,
        "platinum": 36480
      },
      "laps": 3
    },
    "89": {
      "title": "The Dairy Track",
      "track_key": "the-dairy-track",
      "relic_targets": {
        "sapphire": 111360,
        "gold": 87360,
        "platinum": 78720
      },
      "laps": 3
    },
    "97": {
      "title": "Acid Lake",
      "track_key": "acid-lake",
      "relic_targets": {
        "sapphire": 86400,
        "gold": 71040,
        "platinum": 51840
      },
      "laps": 3
    },
    "105": {
      "title": "Tomb Temple",
      "track_key": "tomb-temple",
      "relic_targets": {
        "sapphire": 105600,
        "gold": 81600,
        "platinum": 64320
      },
      "laps": 3
    },
    "113": {
      "title": "Garden Speedway",
      "track_key": "garden-speedway",
      "relic_targets": {
        "sapphire": 38400,
        "gold": 28800,
        "platinum": 19200
      },
      "laps": 3
    },
    "121": {
      "title": "Dracula's Castle",
      "track_key": "draculas-castle",
      "relic_targets": {
        "sapphire": 136320,
        "gold": 120000,
        "platinum": 105600
      },
      "laps": 3
    },
    "129": {
      "title": "Specter Station",
      "track_key": "specter-station"
    },
    "137": {
      "title": "Tizi Challenge",
      "track_key": "tizi-challenge"
    },
    "145": {
      "title": "Sewer Baby Park",
      "track_key": "sewer-baby-park"
    }
  }
}
)ctrpack";
