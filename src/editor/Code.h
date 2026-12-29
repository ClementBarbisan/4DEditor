// The editor's own C++ code: opening it in Visual Studio and rebuilding the editor. Only when the editor runs from its source folder.
#pragma once
#include <string>
#include <vector>

namespace Code {
struct Place { std::string file; int line = 0; };
bool HasSource(const std::string& home);
Place Find(const std::string& home, const std::string& type, bool declaration);     // where a component is written; line 0 if it was not found
bool Open(const std::string& home, const Place& place, std::string& error);         // in the Visual Studio that has the project open, or in a new one; an empty file opens the project only
void Tick();                                                                       // opens the file once a Visual Studio that was just started is ready
Place FromMessage(const std::string& home, const std::string& message);            // of an error like "src/game/Behaviours.cpp(12,3): error C2065: ..."
std::vector<std::string> Errors(const std::string& log, const std::string& home);   // the errors in the output of the compiler, each one once

// Building runs next to the editor. The running program cannot be overwritten, so the new one is made in obj/next and swapped in at the end.
struct Builder {
    enum Kind { Editor, Players };
    bool Start(const std::string& home, Kind kind, std::string& error); void Stop();
    bool Running() const { return process != nullptr; } bool Poll(bool& ok, std::string& log);     // true once, when it has ended
    double Seconds() const; const std::string& Doing() const { return doing; } Kind What() const { return kind; }
    ~Builder() { Stop(); }
private:
    bool Next(std::string& error);
    void* process = nullptr; void* job = nullptr; Kind kind = Editor; std::vector<std::pair<std::string, std::string>> steps; size_t at = 0; std::string home, doing, file, all; unsigned long long begun = 0;
};
std::string NewProgram(const std::string& home);                                    // what the last build made
bool SwapIn(const std::string& program, std::string& error); void RemoveOld();        // replaces this program; the old one is removed at a later start
}
