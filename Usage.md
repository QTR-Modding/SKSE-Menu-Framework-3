
import the SKSEMenuFramework.h into your header file, i reccomend you creating a UI.cpp/UI.h 
```cpp
#include "SKSEMenuFramework.h"
```

Define the render function for your menu entry. Here is an example:

```cpp
void __stdcall UI::Example1::Render() {
    ImGui::InputScalar("form id", ImGuiDataType_U32, &AddFormId, NULL, NULL, "%08X");

    if (ImGui::Button("Search")) {
        LookupForm();
    }

    if (AddBoundObject) {
        ImGui::Text("How much %s would you like to add?", AddBoundObject->GetName());
        ImGui::SliderInt("number", &Configuration::Example1::Number, 1, 100);
        if (ImGui::Button("Add")) {
            auto player = RE::PlayerCharacter::GetSingleton()->As<RE::TESObjectREFR>();
            player->AddObjectToContainer(AddBoundObject, nullptr, Configuration::Example1::Number, nullptr);
        }
    } else {
        ImGui::Text("Form not found");
    }
}
```

You should create a function in order to register your menu entries:

You should check if the user has the menu framework installed before doing anything in the register function

```cpp
if (!SKSEMenuFramework::IsInstalled()) {
    return;
}
```

Before registering any entries, you should choose a section for your menu to be in. It is recommended that you use your mod name as the section name to keep things organized

```cpp
SKSEMenuFramework::SetSection("<menu section name>");
```

Register your menu entry, it will be a page on the Mod Control Panel

```cpp
SKSEMenuFramework::AddSectionItem("Add Item", Example1::Render);
```
Here is what this example will look like (The style of the picture is outdated):

![image](https://github.com/Thiago099/SKSE-Menu-Framework-SDK/assets/66787043/8ebcd191-55a3-498b-bf36-0ca7337eff3a)

## Renaming and deleting menu entries at runtime

Sections and pages use the same rename and delete functions. Identify the target with its full path from the menu root:

```cpp
SKSEMenuFramework::RenameSection("My Mod/Settings/Gameplay", "Combat");
SKSEMenuFramework::DeleteSection("My Mod/Settings/Combat");
```

Top-level sections use a single-segment path:

```cpp
SKSEMenuFramework::RenameSection("My Mod", "My Renamed Mod");
SKSEMenuFramework::DeleteSection("My Renamed Mod");
```

These functions return `true` when the request is accepted. They return `false` for invalid or missing paths, name collisions, or when the installed framework does not support the operation. A new name must be a single non-empty path segment.

Renaming an open page preserves its selection. Deleting the open page, or deleting a section that contains it, clears the selection. The framework does not automatically select another page.

## Opening one page directly

A mod that lists other mods' settings can open the menu on one of them, instead of on the page that was shown last:

```cpp
SKSEMenuFramework::OpenMainMenuAt("My Mod/Settings");
```

A section without a page of its own opens its first page, so `"My Mod"` works too. It returns `false`, and opens nothing, when there is no such page or it is hidden or disabled.

`ForEachPage` calls back once for every page a user can open, with the path `OpenMainMenuAt` takes.

## Organizing and reordering mods

Use the category button beside a mod's archive control to choose a category, move it to **Uncategorized**, or create a new category. **Options > Manage Categories** lets you create, rename, and delete categories. Deleting a category moves its mods to **Uncategorized**.

When no categories exist, mods appear directly in the sidebar without an **Uncategorized** heading or category indentation. Once a category exists, categories appear as collapsible groups in the sidebar. A caret beside each group name points right when collapsed and down when expanded. Multiple groups can stay open, and mod-name search finds matches across categories. Mods follow saved manual ordering, with alphabetical order as the fallback. The category controls also support gamepad navigation and selection.

Drag a mod header onto the upper or lower half of another mod's header to place it before or after that mod. Drop onto a category heading to move the mod to the end of that category, including empty or collapsed categories. Drop onto **Uncategorized** to move it out of a named category. Hovering over a menu or category heading while dragging does not open it. All category headings remain available during a filtered drag, and hovering near the sidebar's top or bottom scrolls the list. Press **Escape** to cancel a drag.

A prominent line with end markers shows the insertion position, below all of a mod's pages when placing it after an expanded mod. Category drops also highlight the destination heading. The drag tooltip identifies the target as **Before**, **After**, or **End of category**, including when the insertion line is outside the visible part of the list.

Each top-level menu section can belong to one category. If a mod registers multiple top-level sections, categorize each section separately. Categories only organize the panel; registered section paths and the developer API are unchanged. A top-level section's category follows it when renamed at runtime and is removed when the section is deleted.

Categories, assignments, mod ordering, and archived menus are saved in `Data/SKSE/Plugins/SKSEMenuFrameworkMenuConfig.json` and restored across game restarts. A failed move save keeps the previous category and order and displays an error.

## Font Awesome

Header file
```cpp
namespace Example4 {
	inline std::string TitleText = "This is an " + FontAwesome::UnicodeToUtf8(0xf2b4) + " Font Awesome usage example";
	inline std::string Button1Text = FontAwesome::UnicodeToUtf8(0xf0e9) + " Umbrella";
	inline std::string Button2Text = FontAwesome::UnicodeToUtf8(0xf06e) + " Eye";
	void __stdcall Render();
}
```
cpp file

```cpp
void __stdcall UI::Example4::Render() {
    FontAwesome::PushBrands();
    ImGui::Text(TitleText.c_str());
    FontAwesome::Pop();

    FontAwesome::PushSolid();
    ImGui::Button(Button1Text.c_str());
    FontAwesome::Pop();

    ImGui::SameLine();

    FontAwesome::PushRegular();
    ImGui::Button(Button2Text.c_str());
    FontAwesome::Pop();
}
```
Here is what this example will look like:

![image](https://github.com/Thiago099/SKSE-Menu-Framework-SDK/assets/66787043/c3b7a913-fbb9-41be-ae38-d4c9efa8e2b3)


You can browse icons and get the Unicode IDs from the [Font Awesome](https://fontawesome.com/search?o=r&m=free) website
![image](https://github.com/Thiago099/SKSE-Menu-Framework-SDK/assets/66787043/ec5f14f1-5658-4f6e-8e60-2342f47f078e)

The regular Futura Condensed faces from the game's `Data/Interface/fonts_*.swf`
files are available as `Futura Condensed (EN)`, `(CN)`, `(JA)`, `(PL)`,
and `(RU)`.

The CN and JA choices automatically merge the localized UI face from their
respective SWF when Chinese or Japanese character glyphs are enabled in the
framework settings. The supplemental faces remain hidden from the font list.

Custom `.ttf` and `.otf` files in `Data/SKSE/Plugins/Fonts` remain available by
filename or filename stem:

```cpp
SKSEMenuFramework::PushFont("Futura Condensed (EN)");
ImGui::Text("This text uses the selected font.");
FontAwesome::Pop();
```

To override those three sizes for one font, place a JSON file with the same base name beside it. For example, `MyFont.json` configures `MyFont.ttf`:

```json
{
  "small": 16.0,
  "default": 32.0,
  "big": 64.0
}
```



## Creating your own windows

Define your window render function

```cpp
void __stdcall UI::Example2::RenderWindow() {
    auto viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2{0.5f, 0.5f});
    ImGui::SetNextWindowSize(ImVec2{viewport->Size.x * 0.4f, viewport->Size.y * 0.4f}, ImGuiCond_Appearing);
    ImGui::Begin("My First Tool##MenuEntiryFromMod",nullptr, ImGuiWindowFlags_MenuBar); // If two mods have the same window name, and they open at the same time.
                                                                                         // The window content will be merged, is good practice to add ##ModName after the window name.
    if (ImGui::BeginMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open..", "Ctrl+O")) { /* Do stuff */
            }
            if (ImGui::MenuItem("Save", "Ctrl+S")) { /* Do stuff */
            }
            if (ImGui::MenuItem("Close", "Ctrl+W")) {
                ExampleWindow->IsOpen = false;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenuBar();
    }
    if (ImGui::Button("Close Window")) {
        ExampleWindow->IsOpen = false;
    }
    ImGui::End();
}
```

Register your window. The register method will return an object with which you can set the `IsOpen` property from anywhere to open and close your window

```cpp
UI::Example2::ExampleWindow = SKSEMenuFramework::AddWindow(Example2::RenderWindow);
UI::Example2::ExampleWindow->IsOpen = true; 
```

Here is the example header

```cpp
namespace Example2{
void __stdcall RenderWindow();
inline MENU_WINDOW ExampleWindow;
}
```

Here is what your window will look like:

![image](https://github.com/Thiago099/SKSE-Menu-Framework-SDK/assets/66787043/c301cc1b-d435-47ad-9bdc-a635fa385986)
