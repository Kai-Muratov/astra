#include "editor/ScriptDocument.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

std::string ReadBinary(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
}

void WriteBinary(const std::filesystem::path& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
}

} // namespace

int main() {
    int failures = 0;
    auto expect = [&](bool condition, const std::string& message) {
        if (!condition) {
            std::cerr << "FAIL: " << message << '\n';
            ++failures;
        }
    };
    const auto temporary = std::filesystem::temp_directory_path() /
        ("astra-script-document-" + std::to_string(
            std::chrono::high_resolution_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(temporary);
    const auto script = temporary / "scene.lua";
    const auto temporarySave = temporary / "scene.lua.tmp";
    const std::string original = "first\r\nsecond line\n";
    WriteBinary(script, original);

    astra::ScriptDocument document;
    std::string error;
    expect(!document.IsOpen() && !document.Dirty(), "document starts closed and clean");
    expect(!document.Save(error) && !error.empty(), "save without a file reports an error");
    expect(!document.Reload(error) && !error.empty(), "reload without a file reports an error");
    expect(document.Open(script, error), "existing Lua text opens");
    expect(document.IsOpen() && document.Path() == script, "open records the source path");
    expect(document.Text() == original && !document.Dirty(), "open preserves exact text and CRLF bytes");

    document.Text() = "edited\ntext\n";
    expect(document.Dirty(), "editing marks the document dirty");
    expect(document.Save(error), "save succeeds");
    expect(!document.Dirty(), "successful save clears dirty state");
    expect(ReadBinary(script) == document.Text(), "save writes the exact edited bytes");
    expect(!std::filesystem::exists(temporarySave), "successful atomic save leaves no temporary file");
    document.Text() = "temporary edit\n";
    expect(document.Dirty(), "a new edit is dirty after save");
    document.Text() = "edited\ntext\n";
    expect(!document.Dirty(), "undo back to saved text clears dirty state");

    document.Text() = "discard me\n";
    WriteBinary(script, "external\n");
    expect(document.Reload(error), "reload reads the current file");
    expect(document.Text() == "external\n" && !document.Dirty(),
        "reload explicitly replaces unsaved text and resets the saved baseline");

    document.Text() = "unsaved\n";
    const auto preservedPath = document.Path();
    const std::string preservedText = document.Text();
    expect(!document.Open(temporary / "missing.lua", error) && !error.empty(),
        "missing Open reports an error");
    expect(document.Path() == preservedPath && document.Text() == preservedText && document.Dirty(),
        "failed Open preserves the current document and unsaved edits");

    const auto nulScript = temporary / "nul.lua";
    WriteBinary(nulScript, std::string("a\0b", 3));
    expect(!document.Open(nulScript, error) && !error.empty(), "NUL-containing input is rejected");
    expect(document.Path() == preservedPath && document.Text() == preservedText,
        "rejected NUL input does not replace the current document");

    const auto largeScript = temporary / "large.lua";
    WriteBinary(largeScript, "x");
    std::filesystem::resize_file(largeScript, astra::ScriptDocument::MaxBytes + 1u);
    expect(!document.Open(largeScript, error) && !error.empty(), "oversized input is rejected");
    expect(document.Path() == preservedPath && document.Text() == preservedText,
        "oversized input does not replace the current document");

    WriteBinary(script, "saved original\n");
    expect(document.Open(script, error), "document reopens for atomic failure testing");
    document.Text() = "must remain dirty\n";
    std::filesystem::create_directory(temporarySave);
    expect(!document.Save(error) && !error.empty(), "temporary-file failure is reported");
    expect(ReadBinary(script) == "saved original\n", "failed save preserves the original file bytes");
    expect(document.Dirty() && document.Text() == "must remain dirty\n",
        "failed save preserves unsaved editor text and dirty state");
    std::error_code ignored;
    std::filesystem::remove_all(temporarySave, ignored);

    document.Close();
    expect(!document.IsOpen() && document.Text().empty() && !document.Dirty(),
        "close clears path, text and saved baseline");
    std::filesystem::remove_all(temporary, ignored);
    if (failures == 0) std::cout << "All script document tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
