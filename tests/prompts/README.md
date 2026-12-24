# Prompt render tests

`test_world_chat.py` renders World chat's SkyrimNet template (`snchatbox_world_chat.prompt`) for each kind of turn
(you wrote, an event, a follow-up, a quiet channel) and each language and emoji setting, and checks what comes out.
It also checks that the Skyrim emojis offered to the model (`src/WorldChat.cpp`) are the ones the page draws.

`render.cpp` renders one template with [Inja](https://github.com/pantor/inja), the engine SkyrimNet's templates are
based on, and mocks `render_character_profile`. `{% elif %}` is accepted and `## ` headings are text, as in SkyrimNet.

```
g++ -std=c++17 -I INJA/single_include -I INJA/third_party/include tests/prompts/render.cpp -o render
python3 -I tests/prompts/test_world_chat.py ./render
```

`INJA` is a checkout of Inja (header-only; its `third_party/include` holds nlohmann/json). Every case runs twice, with
and without Inja's block trimming, so the prompt reads the same either way.
