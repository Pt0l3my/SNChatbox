// Renders a SkyrimNet template with Inja (the engine SkyrimNet's templates are based on) and the variables in a JSON
// file. argv: template file, variables json file, [trim]  ("trim" turns on trim_blocks + lstrip_blocks).
// Mocked SkyrimNet function: render_character_profile(part, uuid) -> "<part profile of uuid>".
#include <inja/inja.hpp>
#include <fstream>
#include <iostream>
#include <sstream>
using json = nlohmann::json;

int main(int argc, char** argv) {
    std::ifstream tf(argv[1]); std::stringstream ts; ts << tf.rdbuf();
    std::ifstream vf(argv[2]); json data = json::parse(vf);
    const bool trim = argc > 3 && std::string(argv[3]) == "trim";
    inja::Environment env;
    env.set_line_statement("\x01\x01");  // SkyrimNet prompts use "## " headings, so line statements are off there
    if (trim) { env.set_trim_blocks(true); env.set_lstrip_blocks(true); }
    env.add_callback("render_character_profile", 2, [](inja::Arguments& a) -> json {
        return "<" + a.at(0)->get<std::string>() + " profile of " + a.at(1)->dump() + ">"; });
    std::string src = ts.str();
    for (std::size_t i; (i = src.find("{% elif ")) != std::string::npos;) src.replace(i, 8, "{% else if ");
    try { std::cout << env.render(src, data); }
    catch (const std::exception& e) { std::cout << "RENDER ERROR: " << e.what(); return 2; }
}
