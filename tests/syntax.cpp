#include "syntax.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
namespace fs = std::filesystem;

void check(bool condition, std::string_view what)
{
    if (!condition)
    {
        throw std::runtime_error(std::string(what));
    }
}

struct fixture
{
    fs::path dir = fs::temp_directory_path() /
                   ("pacend-syntax-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));

    fixture()
    {
        check(fs::create_directory(dir), "cannot create test directory");
    }

    ~fixture()
    {
        std::error_code ignored;
        fs::remove_all(dir, ignored);
    }

    std::vector<pacend::directive> parse(std::string_view text, std::string_view globals = {}) const
    {
        std::ofstream(dir / "nginx.conf") << text;
        return globals.empty() ? pacend::parse_config(dir / "nginx.conf")
                               : pacend::parse_config(dir / "nginx.conf", globals);
    }

    void reject(std::string_view text, std::string_view location = "nginx.conf:1:", std::string_view globals = {}) const
    {
        try
        {
            parse(text, globals);
        }
        catch (const std::runtime_error& e)
        {
            check(std::string_view(e.what()).contains(location), e.what());
            return;
        }
        throw std::runtime_error("unexpectedly accepted " + std::string(text));
    }
};

void test()
{
    const fixture files;
    fs::create_directory(files.dir / "conf.d");
    std::ofstream(files.dir / "conf.d/b.conf") << "include other.conf;";
    std::ofstream(files.dir / "conf.d/a.conf") << "# hosts\nlisten 80;";
    std::ofstream(files.dir / "other.conf") << "server_name example.org;";
    auto config = files.parse(R"(# first line
http {
  server {include conf.d/*.conf; include missing/*.conf;
    # Quotes, escapes and variables
    location = /page {
      add_header X-Test "hello #\";}\nworld";
      return 200 $scheme://${host}/a\ b\;c;
      empty '' "";
    }
  }
})");
    check(config.size() == 1 && config[0].block && config[0].line == 2, "http block");
    const auto& server = config.at(0).children.at(0).children;
    check(server.size() == 3 && server[0].name == "listen" && server[1].name == "server_name", "include expansion");
    check(server[0].file.filename() == "a.conf" && server[0].line == 2, "included source location");
    const auto& location = server[2].children;
    check(server[2].args.at(0) == "=" && server[2].line == 5, "location");
    check(location.at(0).args.at(1) == "hello #\";}\nworld", "quoted argument");
    check(location.at(1).args.at(1) == "$scheme://${host}/a b;c", "variable and escaped separators");
    check(location.at(2).args == std::vector<std::string>{"", ""}, "empty arguments");

    const std::string lua = R"lua(
      local x = {content = {[[}]], [==[ } ]=] ]==], "abc\"}", '\'}'}} -- }
      --[=[ } ]=]
      ngx.say(#x.content, x.content[1])
    )lua";
    auto blocks = files.parse("access_by_lua_block { ngx.ctx.value = {} }\ncontent_by_lua_block {" + lua + "}\nend;");
    check(blocks.at(0).block && blocks.at(0).args.at(0) == " ngx.ctx.value = {} ", "access source");
    check(blocks.at(1).block && blocks.at(1).args.at(0) == lua, "content source");
    check(blocks.at(2).line == 7, "line after Lua block");

    const auto main = files.dir / "nginx.conf";
    const std::string original = "# original\r\ninclude conf.d/*.conf;\ninclude ./other.conf;";
    std::ofstream(main, std::ios::binary) << original;
    std::vector<std::pair<fs::path, std::string>> dump;
    const auto merged = pacend::parse_config(main, "daemon off;\npid 'logs/main pid';", &dump);
    check(merged.size() == 5 && merged[0].name == "daemon" && merged[1].args.at(0) == "logs/main pid",
          "command line directives precede file");
    check(merged[1].line == 2 && merged[1].file == "command line", "command line location");
    check(merged[2].name == "listen" && merged[3].name == merged[4].name, "repeated includes still apply");
    check(dump.size() == 4 && dump[0].first == main && dump[0].second == original, "unique verbatim file dump");
    check(dump[1].second == "# hosts\nlisten 80;" && dump[2].first.filename() == "b.conf" &&
              dump[3].first.filename() == "other.conf",
          "include dump order");
    files.reject("", "command line:1:", "daemon off");
    files.reject("", "command line:1:", "events {}");

    std::ofstream(files.dir / "loop.conf") << "\ninclude nginx.conf;";
    files.reject("include loop.conf;", "loop.conf:2: recursive include");
    files.reject("include absent.conf;");
    files.reject("include x y;");
    files.reject("http {\nlisten 80;\n");
    files.reject("http {\nlisten 80 }", "nginx.conf:2:");
    files.reject("}");
    files.reject("word 'unfinished;");
    files.reject("return 200 ${name;");
    files.reject("access_by_lua_block;");
    files.reject("content_by_lua_block { local t = {} -- }");
    files.reject("content_by_lua_block { ngx.print([=[ } ]] }");
    files.reject("content_by_lua_block { ngx.say('abc }");
}
} // namespace

int main()
{
    try
    {
        test();
        std::cout << "syntax tests passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
