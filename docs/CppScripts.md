# 4DSpace with C++ Scripting Example Scene

This is an example scene demonstrating C++ scripted components in 4DSpace.

**Features demonstrated:**
- RotatingBox component (pure C++)
- SpinningTesseract component (hybrid C++/Lua)
- BouncingBall component
- Custom shader attached via C++ script

**How to use:**

1. Copy the entire `src/game` directory to your project's source folder
2. Compile the editor with C++ scripting support enabled
3. In the Scene view, you'll see components like "RotatingBox" available in the Add Component menu
4. Attach a component to any GameObject and configure it in the Inspector

**Example scripts included:**

- `src/game/ExampleCppScripts.cpp` - Basic rotating box example
- `src/game/CxxScript_impl.cpp` - Implementation of C++ scripting runtime
- `src/engine/CxxScript.h` - Header file for CXX script component
- `src/editor/CxxScriptView.cpp/h` - UI panel for editing C++ scripts

**C++ Scripting Support:**

The editor now supports two types of scripts:

1. **Lua Scripts** (traditional): Editable .lua files in the editor's Script panel
2. **C++ Scripts**: Compiled components that offer:
   - Better debugging with Visual Studio breakpoints
   - Type safety and IDE features
   - Direct access to engine C++ APIs without Lua bindings
   - Ability to modify the engine source code directly

**Usage Example:**

To add a rotating box to your scene:

```lua
-- Using Lua (traditional way)
function start()
    self:AddComponent(Rotator4D, { speed = 10 })
end
```

Or using C++ component (new way):

```cpp
// src/game/YourComponent.h
struct YourComponent : Component {
    float speed = 5;
    
    const char* TypeName() const override { return "YourComponent"; }
    void Reflect(Visitor& v) override { v.Float("Speed", speed); }
    void Update(Scene& s, float dt) override {
        owner->transform.rotation.a[0] += speed * dt;
    }
};

REGISTER_COMPONENT(YourComponent, "Scripts");
```

Then in the editor:
1. Right-click GameObject -> Add Component -> Scripts -> YourComponent
2. Adjust properties in Inspector
3. See it work immediately when you play

The C++ script is compiled as part of your game and runs at runtime. Any errors during compilation will be shown in the Console panel before building.
