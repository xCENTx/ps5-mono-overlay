// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Desktop mock tests for rendering, input, and session lifecycle.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#include "../host/HostSession.hpp"
#include "../src/ClientFrame.hpp"
#include "../src/InputTracker.hpp"
#include "../src/Lifecycle.hpp"
#include "../host/PadReader.hpp"
#include "../src/FocusLease.hpp"
#include "../examples/controller-menu.hpp"
// Host-only test of the renderer's retained widgets and lifecycle.
#include "ps5-overlay.hpp"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct MonoDomain
{
};

struct MonoAssembly
{
};

struct MonoImage
{
};

struct MonoClass
{
    std::string name;
};

struct MonoType
{
    int type;
};

struct MonoMethodSignature
{
    unsigned count;
    MonoType type;
};

struct MonoMethod
{
    std::string name;
    MonoClass* cls;
    MonoMethodSignature sig;
};

struct MonoProperty
{
    MonoMethod getter, setter;
};

struct MonoArray
{
};

struct MonoString
{
};

struct MonoObject
{
    std::string type, name, text;
    float x = 0, y = 0, width = 0, height = 0;
    MonoObject* parent = nullptr;
    std::vector<MonoObject*> children;
    std::vector<unsigned char> bytes;
    unsigned char value[32] = {};
    int fontSize = 0;
    float rgba[4] = {};
};

namespace
{
    MonoDomain dom;
    MonoAssembly assembly;
    MonoImage image;
    MonoObject rootA, rootB, scene, error;
    MonoObject* currentRoot = &rootA;
    bool attached = true, failRemove = false, failAppend = false, failSetter = false;
    unsigned appendCount = 0, setCount = 0, failAppendAfter = 0;
    std::map<std::string, MonoClass> classes;
    std::map<std::string, MonoMethod> methods;
    std::map<std::string, MonoProperty> props;
    std::map<std::uint32_t, MonoObject*> handles;
    std::vector<std::unique_ptr<MonoObject>> objects;
    std::uint32_t nextHandle = 1;

    MonoObject* New(const std::string& type)
    {
        objects.push_back(std::make_unique<MonoObject>());
        objects.back()->type = type;
        return objects.back().get();
    }

    void FontCtor(void* p, int size, int, int)
    {
        std::memcpy(p, &size, sizeof size);
    }

    void ColorCtor(void* p, float r, float g, float b, float a)
    {
        float rgba[] = {r, g, b, a};
        std::memcpy(p, rgba, sizeof rgba);
    }
}

extern "C"
{
    MonoDomain* mono_domain_get()
    {
        return attached ? &dom : nullptr;
    }

    MonoAssembly* mono_domain_assembly_open(MonoDomain*, const char*)
    {
        return &assembly;
    }

    MonoImage* mono_assembly_get_image(MonoAssembly*)
    {
        return &image;
    }

    MonoClass* mono_class_from_name(MonoImage*, const char*, const char* name)
    {
        return &classes.try_emplace(name, MonoClass{name}).first->second;
    }

    MonoMethod* mono_class_get_method_from_name(MonoClass* c, const char* name, int n)
    {
        auto key = c->name + ":" + name + ":" + std::to_string(n);
        return &methods.try_emplace(key, MonoMethod{name, c, {static_cast<unsigned>(n), {0}}}).first->second;
    }

    MonoProperty* mono_class_get_property_from_name(MonoClass* c, const char* name)
    {
        auto key = c->name + ":" + name;
        return &props
                    .try_emplace(key, MonoProperty{{"get_" + std::string(name), c, {0, {0}}},
                                                   {"set_" + std::string(name), c, {1, {0}}}})
                    .first->second;
    }

    MonoMethod* mono_property_get_get_method(MonoProperty* p)
    {
        return &p->getter;
    }

    MonoMethod* mono_property_get_set_method(MonoProperty* p)
    {
        return &p->setter;
    }

    MonoString* mono_string_new(MonoDomain*, const char* text)
    {
        auto o = New("String");
        o->text = text;
        return reinterpret_cast<MonoString*>(o);
    }

    MonoObject* mono_object_new(MonoDomain*, MonoClass* c)
    {
        return New(c->name);
    }

    void* mono_object_unbox(MonoObject* o)
    {
        return o->value;
    }

    void* mono_compile_method(MonoMethod* m)
    {
        if (m->cls->name == "UIFont")
            return reinterpret_cast<void*>(&FontCtor);
        if (m->cls->name == "UIColor")
            return reinterpret_cast<void*>(&ColorCtor);
        return nullptr;
    }

    std::uint32_t mono_gchandle_new(MonoObject* o, int pinned)
    {
        assert(o && pinned == 1);
        auto id = nextHandle++;
        handles[id] = o;
        return id;
    }

    MonoObject* mono_gchandle_get_target(std::uint32_t id)
    {
        return handles.at(id);
    }

    void mono_gchandle_free(std::uint32_t id)
    {
        assert(handles.erase(id) == 1);
    }

    MonoMethod* mono_class_get_methods(MonoClass* c, void** it)
    {
        if (*it)
            return nullptr;
        *it = c;
        if (c->name == "Texture2D")
        {
            auto m = mono_class_get_method_from_name(c, ".ctor", 2);
            m->sig.type.type = 0x1d;
            return m;
        }
        if (c->name == "ImageAsset")
            return mono_class_get_method_from_name(c, ".ctor", 1);
        return nullptr;
    }

    const char* mono_method_get_name(MonoMethod* m)
    {
        return m->name.c_str();
    }

    MonoMethodSignature* mono_method_signature(MonoMethod* m)
    {
        return &m->sig;
    }

    unsigned mono_signature_get_param_count(MonoMethodSignature* s)
    {
        return s->count;
    }

    MonoType* mono_signature_get_params(MonoMethodSignature* s, void**)
    {
        return &s->type;
    }

    int mono_type_get_type(MonoType* t)
    {
        return t->type;
    }

    char* mono_type_get_name(MonoType*)
    {
        constexpr char name[] = "Sce.PlayStation.Core.Graphics.Texture";
        auto out = static_cast<char*>(std::malloc(sizeof name));
        std::memcpy(out, name, sizeof name);
        return out;
    }

    void mono_free(void* p)
    {
        std::free(p);
    }

    MonoClass* mono_get_byte_class()
    {
        return mono_class_from_name(&image, "System", "Byte");
    }

    MonoArray* mono_array_new(MonoDomain*, MonoClass*, std::uintptr_t size)
    {
        auto o = New("Array");
        o->bytes.resize(size);
        return reinterpret_cast<MonoArray*>(o);
    }

    char* mono_array_addr_with_size(MonoArray* a, int, std::uintptr_t index)
    {
        return reinterpret_cast<char*>(reinterpret_cast<MonoObject*>(a)->bytes.data() + index);
    }

    MonoObject* mono_runtime_invoke(MonoMethod* m, void* raw, void** args, MonoObject** exception)
    {
        auto o = static_cast<MonoObject*>(raw);
        *exception = nullptr;
        if (m->name == "FindContainerSceneByPath")
            return currentRoot ? &scene : nullptr;
        if (m->name == "get_RootWidget")
            return currentRoot;
        if (m->name == "AppendChild")
        {
            if (failAppend || (failAppendAfter && --failAppendAfter == 0))
            {
                failAppend = false;
                *exception = &error;
                return nullptr;
            }
            auto child = static_cast<MonoObject*>(args[0]);
            assert(!child->parent);
            o->children.push_back(child);
            child->parent = o;
            ++appendCount;
        }
        else if (m->name == "RemoveFromParent")
        {
            if (failRemove)
            {
                *exception = &error;
                return nullptr;
            }
            if (o->parent)
            {
                auto& list = o->parent->children;
                list.erase(std::remove(list.begin(), list.end(), o), list.end());
                o->parent = nullptr;
            }
        }
        else if (m->name == ".ctor" && m->cls->name == "Texture2D")
        {
            auto bytes = static_cast<MonoObject*>(args[0]);
            assert(bytes->bytes.size() == 1108 && bytes->bytes[0] == 0x89 && bytes->bytes[1] == 'P');
            o->bytes = bytes->bytes;
        }
        else if (m->name == ".ctor" && m->cls->name == "ImageAsset")
        {
            o->bytes = static_cast<MonoObject*>(args[0])->bytes;
        }
        else if (m->name.starts_with("set_"))
        {
            if (failSetter)
            {
                failSetter = false;
                *exception = &error;
                return nullptr;
            }
            assert(o && args && args[0]);
            ++setCount;
            if (m->name == "set_X")
                o->x = *static_cast<float*>(args[0]);
            if (m->name == "set_Y")
                o->y = *static_cast<float*>(args[0]);
            if (m->name == "set_Width")
                o->width = *static_cast<float*>(args[0]);
            if (m->name == "set_Height")
                o->height = *static_cast<float*>(args[0]);
            if (m->name == "set_Text")
                o->text = static_cast<MonoObject*>(args[0])->text;
            if (m->name == "set_Name")
                o->name = static_cast<MonoObject*>(args[0])->text;
            if (m->name == "set_Image")
                o->bytes = static_cast<MonoObject*>(args[0])->bytes;
            if (m->name == "set_Font")
                std::memcpy(&o->fontSize, args[0], sizeof o->fontSize);
            if (m->name == "set_TextColor")
                std::memcpy(o->rgba, args[0], sizeof o->rgba);
        }
        return nullptr;
    }
}

bool RenderDemo(bool visible, unsigned selected, bool enabled);
bool ShutdownDemo();

namespace
{
    using namespace NF::Overlay;

    std::uint32_t Be32(const std::vector<unsigned char>& data, unsigned at)
    {
        return (std::uint32_t(data.at(at)) << 24) | (std::uint32_t(data.at(at + 1)) << 16) |
               (std::uint32_t(data.at(at + 2)) << 8) | data.at(at + 3);
    }

    void CheckPng(const MonoObject* rect, Color color)
    {
        const auto& png = rect->bytes;
        assert(png.size() == 1108);
        for (unsigned pos = 8; pos < png.size();)
        {
            unsigned n = Be32(png, pos);
            pos += 4;
            std::uint32_t crc = 0xffffffffu;
            for (unsigned i = pos; i < pos + 4 + n; ++i)
            {
                crc ^= png.at(i);
                for (int bit = 0; bit < 8; ++bit)
                    crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
            }
            assert((crc ^ 0xffffffffu) == Be32(png, pos + n + 4));
            std::string type(reinterpret_cast<const char*>(png.data() + pos), 4);
            unsigned body = pos + 4;
            if (type == "IHDR")
            {
                assert(Be32(png, body) == 16 && Be32(png, body + 4) == 16);
            }
            if (type == "IDAT")
            {
                assert(n == 1051 && png.at(body) == 0x78 && png.at(body + 1) == 0x01);
                assert(png.at(body + 2) == 1);
                assert((png.at(body + 3) | (png.at(body + 4) << 8)) == 1040);
                std::uint32_t a = 1, b = 0;
                unsigned idx = body + 7;
                for (unsigned y = 0; y < 16; ++y)
                {
                    assert(png.at(idx++) == 0);
                    for (unsigned x = 0; x < 16; ++x)
                    {
                        assert(png.at(idx++) == color.r);
                        assert(png.at(idx++) == color.g);
                        assert(png.at(idx++) == color.b);
                        assert(png.at(idx++) == color.a);
                    }
                }
                for (unsigned i = body + 7; i < idx; ++i)
                {
                    a = (a + png.at(i)) % 65521;
                    b = (b + a) % 65521;
                }
                assert(Be32(png, idx) == ((b << 16) | a));
            }
            pos += n + 8;
        }
    }

    void SubmitPair(bool reverse, Color color, const char* text, int fontSize)
    {
        assert(BeginFrame());
        if (reverse)
            assert(DrawText("text", 10, 20, text, fontSize, color));
        assert(DrawRect("background", 5, 10, 120, 100, color));
        if (!reverse)
            assert(DrawText("text", 10, 20, text, fontSize, color));
        assert(EndFrame());
    }
}

int main()
{
    using namespace NF::Overlay;
    assert(!EndFrame() && GetLastError() == Error::FrameNotOpen);
    assert(BeginFrame());
    assert(!BeginFrame() && GetLastError() == Error::FrameAlreadyOpen);
    CancelFrame();

    attached = false;
    assert(!RenderDemo(true, 0, false) && GetLastError() == Error::RuntimeUnavailable);
    attached = true;
    assert(RenderDemo(true, 0, false));
    assert(rootA.children.size() == 6 && handles.size() == 7);
    assert(rootA.children[2]->text == "NightFyre Overlay" && rootA.children[2]->fontSize == 24);
    CheckPng(rootA.children[0], {17, 23, 31, 242});
    CheckPng(rootA.children[1], {37, 86, 148, 255});
    unsigned initialAppends = appendCount, initialSets = setCount;
    assert(RenderDemo(true, 0, false));
    assert(appendCount == initialAppends && setCount == initialSets);
    assert(RenderDemo(true, 1, true));
    assert(appendCount == initialAppends && rootA.children[1]->y == 168);
    assert(rootA.children[3]->text == "Demo option: ON");

    // Invalid frames don't replace the last valid widget tree.
    assert(BeginFrame());
    assert(DrawRect("duplicate", 0, 0, 10, 10, {}));
    assert(!DrawText("duplicate", 0, 0, "empty") && GetLastError() == Error::DuplicateId);
    assert(!EndFrame() && GetLastError() == Error::DuplicateId && rootA.children.size() == 6);
    assert(BeginFrame());
    assert(!DrawRect("invalid", 0, 0, -1, 10, {}) && GetLastError() == Error::InvalidArgument);
    assert(!EndFrame() && rootA.children.size() == 6);
    assert(BeginFrame());
    assert(!DrawText("nan", std::numeric_limits<float>::quiet_NaN(), 0, "test"));
    CancelFrame();

    // Any ID, geometry, RGBA, text, font size and submission order work.
    Color red{240, 30, 10, 140}, green{21, 222, 77, 220};
    SubmitPair(false, red, "First", 18);
    assert(rootA.children.size() == 2 && rootA.children[0]->name == "nf_overlay_background");
    CheckPng(rootA.children[0], red);
    initialAppends = appendCount;
    auto originalRect = rootA.children[0];
    SubmitPair(false, green, "Changed", 32);
    assert(appendCount == initialAppends && rootA.children[0] == originalRect);
    CheckPng(rootA.children[0], green);
    assert(rootA.children[1]->text == "Changed" && rootA.children[1]->fontSize == 32);
    assert(rootA.children[1]->rgba[1] == green.g / 255.0f);
    SubmitPair(true, green, "Changed", 32);
    assert(rootA.children.size() == 2 && rootA.children[0]->type == "Label");

    // Scene replacement, empty frames, cleanup failures.
    currentRoot = &rootB;
    SubmitPair(true, green, "Changed", 32);
    assert(rootA.children.empty() && rootB.children.size() == 2);
    assert(RenderDemo(false, 0, false) && rootB.children.empty() && handles.empty());
    assert(RenderDemo(true, 0, false));

    failRemove = true;
    assert(!ShutdownDemo() && GetLastError() == Error::CleanupPending && !handles.empty());
    failRemove = false;
    assert(ShutdownDemo() && rootB.children.empty() && handles.empty());

    failAppend = true;
    assert(!RenderDemo(true, 0, false) && GetLastError() == Error::NativeCallFailed && handles.empty());
    failAppendAfter = 3;
    assert(!RenderDemo(true, 0, false) && GetLastError() == Error::NativeCallFailed);
    assert(rootB.children.empty() && handles.empty());
    assert(RenderDemo(true, 0, false));
    failSetter = true;
    assert(!RenderDemo(true, 1, true) && GetLastError() == Error::NativeCallFailed);
    assert(rootB.children.empty() && handles.empty());
    assert(RenderDemo(true, 0, false));
    currentRoot = nullptr;
    assert(!RenderDemo(true, 0, false) && GetLastError() == Error::SceneUnavailable && handles.empty());
    currentRoot = &rootB;

    // Max command count is bounded; exceeding it rejects the entire frame.
    assert(BeginFrame());
    for (unsigned i = 0; i < MaxCommands; ++i)
    {
        char id[24] = {};
        std::snprintf(id, sizeof id, "item_%u", i);
        assert(DrawText(id, 0, float(i), "test"));
    }
    assert(!DrawText("too_many", 0, 0, "test") && GetLastError() == Error::CapacityExceeded);
    assert(!EndFrame() && rootB.children.empty() && handles.empty());
    assert(BeginFrame());
    for (unsigned i = 0; i < MaxCommands; ++i)
    {
        char id[24] = {};
        std::snprintf(id, sizeof id, "item_%u", i);
        assert(DrawText(id, 0, float(i), "test"));
    }
    assert(EndFrame() && rootB.children.size() == MaxCommands && handles.size() == MaxCommands + 1);
    assert(Shutdown());
    assert(rootB.children.empty() && handles.empty());
    // Client command builder and host session use the same drawing backend as above.
    static Client::Frame client;
    static Host::Session host;
    static Wire::Request command;
    command.header.session = 123;
    command.header.sequence = 1;
    command.header.op = Wire::Op::Hello;
    auto ack = host.Process(command);
    assert(Wire::Matches(ack, command.header) && ack.error == 0 && !ack.visible);
    assert(client.Begin() == Error::None);
    assert(client.Rect("panel", 5, 10, 120, 100, red) == Error::None);
    assert(client.Text("title", 10, 20, "Resident", 24, green) == Error::None);
    assert(client.Finish() == Error::None);
    client.request.header.session = 123;
    client.request.header.sequence = 2;
    assert(Wire::Valid(client.request));
    ack = host.Process(client.request);
    assert(ack.error == 0 && ack.visible && rootB.children.size() == 2);
    assert(rootB.children[1]->text == "Resident");
    command.header.op = Wire::Op::Hide;
    command.header.sequence = 3;
    ack = host.Process(command);
    assert(ack.error == 0 && !ack.visible && handles.empty());
    command.header.op = Wire::Op::Show;
    command.header.sequence++;
    ack = host.Process(command);
    assert(ack.error == 0 && ack.visible && rootB.children.size() == 2);
    assert(host.Process(command).error == static_cast<unsigned>(Error::ProtocolError));
    currentRoot = &rootA;
    host.Refresh();
    assert(rootB.children.empty() && rootA.children.size() == 2);
    // Malformed command and another logical session cannot replace the UI.
    client.request.commands[1].kind = static_cast<Wire::Kind>(999);
    assert(host.Process(client.request).error == static_cast<unsigned>(Error::ProtocolError));
    command.header.session = 999;
    command.header.op = Wire::Op::Hide;
    assert(host.Process(command).error == static_cast<unsigned>(Error::ProtocolError));
    command.header.session = 123;
    command.header.op = Wire::Op::Close;
    command.header.sequence++;
    failRemove = true;
    assert(host.Process(command).error == static_cast<unsigned>(Error::CleanupPending));
    failRemove = false;
    host.Refresh();
    assert(handles.empty());
    command.header.sequence++;
    assert(host.Process(command).error == 0);
    // A Close whose response was lost may be safely retried.
    command.header.sequence++;
    assert(host.Process(command).error == 0 && handles.empty());

    // New client reuses the same resident session without reinitializing its host.
    command.header.session = 456;
    command.header.sequence = 1;
    command.header.op = Wire::Op::Hello;
    assert(host.Process(command).error == 0);
    assert(client.Begin() == Error::None);
    assert(client.Text("new", 0, 0, "Fresh session", 20, {}) == Error::None);
    assert(client.Finish() == Error::None);
    client.request.header.session = 456;
    client.request.header.sequence = 2;
    currentRoot = nullptr;
    assert(host.Process(client.request).error == static_cast<unsigned>(Error::SceneUnavailable));
    currentRoot = &rootB;
    host.Refresh();
    assert(rootB.children.size() == 1);
    command.header.op = Wire::Op::Close;
    command.header.sequence = 3;
    assert(host.Process(command).error == 0 && handles.empty());
    // Hello must remove a previous client's abandoned widgets and pad lease,
    // even if that consumer never sent Close.
    command.header.session = 900;
    command.header.sequence = 1;
    command.header.op = Wire::Op::Hello;
    assert(host.Process(command).error == 0);
    assert(client.Begin() == Error::None && client.Text("abandoned", 0, 0, "Old menu", 20, {}) == Error::None);
    assert(client.Finish() == Error::None);
    client.request.header.session = 900;
    client.request.header.sequence = 2;
    assert(host.Process(client.request).visible && !handles.empty());
    command.header.op = Wire::Op::EnableInput;
    command.header.sequence = 3;
    assert(host.Process(command).error == 0 && host.InputOwner() == 900);
    command.header.session = 901;
    command.header.sequence = 1;
    command.header.op = Wire::Op::Hello;
    assert(host.Process(command).error == 0 && handles.empty() && host.InputOwner() == 0);
    client.request.header.sequence = 4;
    assert(host.Process(client.request).error == static_cast<unsigned>(Error::ProtocolError));
    command.header.op = Wire::Op::Close;
    command.header.sequence = 2;
    assert(host.Process(command).error == 0);
    assert(client.Begin() == Error::None);
    assert(client.Rect("a", 0, 0, 1, 1, {}) == Error::None);
    assert(client.Text("a", 0, 0, "duplicate", 20, {}) == Error::DuplicateId);
    assert(client.Finish() == Error::DuplicateId);
    auto stale = Wire::Reply(command.header, Error::None, false);
    command.header.sequence++;
    assert(!Wire::Matches(stale, command.header));
    // Input snapshots are versioned and scoped to the current client.
    Client::InputTracker tracker;
    InputState input{};
    Wire::PadSnapshot sample{};
    sample.session = 456;
    sample.sampledAt = 10;
    sample.connected = 1;
    sample.buttons = Button::Left | Button::Options;
    assert(tracker.Consume(sample, 456, 10, input) && input.connected);
    assert(!input.ChordPressed(Button::Left | Button::Options)); // baseline
    sample.sampledAt++;
    sample.buttons = 0;
    assert(tracker.Consume(sample, 456, 11, input) && input.released);
    sample.sampledAt++;
    sample.buttons = Button::Left | Button::Options;
    assert(tracker.Consume(sample, 456, 12, input) && input.ChordPressed(Button::Left | Button::Options));
    Demo::Menu menu;
    assert(menu.Update(input) == Demo::Action::Hide && !menu.visible);
    assert(tracker.Consume(sample, 456, 12, input) && !input.pressed);
    assert(menu.Update(input) == Demo::Action::None); // held chord
    sample.sampledAt++;
    sample.buttons = Button::Down;
    assert(tracker.Consume(sample, 456, 13, input) && menu.Update(input) == Demo::Action::None);
    sample.sampledAt++;
    sample.buttons = Button::Left | Button::Options;
    assert(tracker.Consume(sample, 456, 14, input) && menu.Update(input) == Demo::Action::Show);
    sample.sampledAt++;
    sample.buttons = Button::Up;
    assert(tracker.Consume(sample, 456, 15, input) && menu.Update(input) == Demo::Action::Redraw);
    assert(menu.selection == 2);
    sample.sampledAt++;
    sample.buttons = Button::Cross;
    assert(tracker.Consume(sample, 456, 16, input) && menu.Update(input) == Demo::Action::Close);
    input.Consume(Button::Cross);
    assert(!input.IsDown(Button::Cross) && !input.WasPressed(Button::Cross));
    assert(!tracker.Consume(sample, 999, 16, input) && !input.connected);
    assert(!tracker.Consume(sample, 456, 2000, input) && !input.connected);
    sample.sampledAt = 2001;
    assert(tracker.Consume(sample, 456, 2001, input) && !input.pressed); // no phantom accept
    sample.sampledAt++;
    sample.connected = 0;
    assert(tracker.Consume(sample, 456, 2002, input) && !input.connected);
    sample.sampledAt++;
    sample.connected = 1;
    assert(tracker.Consume(sample, 456, 2003, input) && !input.pressed);
    // Console-verified raw PS mask; only new presses cause a dismissal.
    static_assert(Button::PS == 0x00010000u);
    sample.sampledAt++;
    sample.buttons = 0;
    assert(tracker.Consume(sample, 456, 2004, input) && !input.WasPressed(Button::PS));
    sample.sampledAt++;
    sample.buttons = 0x00010000u | Button::Cross;
    assert(tracker.Consume(sample, 456, 2005, input) && input.WasPressed(Button::PS));
    assert(input.WasPressed(Button::Cross)); // PS dismissal takes precedence in PollInput
    assert(tracker.Consume(sample, 456, 2005, input) && !input.WasPressed(Button::PS));
    sample.sampledAt++;
    sample.buttons = 0;
    assert(tracker.Consume(sample, 456, 2006, input) && (input.released & Button::PS));
    assert(!input.WasPressed(Button::PS));
    // Create/Share has a distinct bit from PS and menu buttons.
    static_assert(Button::Share == 0x00000001u);
    sample.sampledAt++;
    sample.buttons = Button::Share | Button::Cross;
    assert(tracker.Consume(sample, 456, 2007, input) && input.WasPressed(Button::Share));
    assert(input.WasPressed(Button::PS | Button::Share) && !input.WasPressed(Button::PS));
    assert(tracker.Consume(sample, 456, 2007, input) && !input.WasPressed(Button::PS | Button::Share));
    sample.sampledAt++;
    sample.buttons = 0;
    assert(tracker.Consume(sample, 456, 2008, input) && (input.released & Button::Share));
    assert(!input.WasPressed(Button::PS | Button::Share));
    // Opt-in input belongs to the current host session, including while hidden.
    command.header.session = 789;
    command.header.sequence = 1;
    command.header.op = Wire::Op::Hello;
    assert(host.Process(command).error == 0 && host.InputOwner() == 0);
    command.header.sequence++;
    command.header.op = Wire::Op::EnableInput;
    assert(host.Process(command).error == 0 && host.InputOwner() == 789);
    command.header.sequence++;
    command.header.op = Wire::Op::Hide;
    assert(host.Process(command).error == 0 && host.InputOwner() == 789);
    command.header.sequence++;
    command.header.op = Wire::Op::Close;
    assert(host.Process(command).error == 0 && host.InputOwner() == 0);

    // Validate the pad reader without making a native call on the test PC.
    static int borrowed = 9, openCount = 0, closeCount = 0, reading = 1;
    static std::uint32_t nativeButtons = Button::Cross;
    Host::PadReader reader({[](int* user)
                            {
                                *user = 1;
                                return 0;
                            },
                            [](int, int, int) { return borrowed; },
                            [](int, int, int, const void*)
                            {
                                ++openCount;
                                return 10;
                            },
                            [](int, void* raw)
                            {
                                if (!reading)
                                    return -1;
                                std::memcpy(raw, &nativeButtons, 4);
                                static_cast<unsigned char*>(raw)[0x4c] = 1;
                                return 0;
                            },
                            [](int)
                            {
                                ++closeCount;
                                return 0;
                            }});
    assert(reader.Read(1).connected && reader.Read(2).buttons == Button::Cross);
    reader.Stop();
    assert(closeCount == 0 && openCount == 0);
    borrowed = -1;
    assert(reader.Read(3).connected && openCount == 1);
    reading = 0;
    assert(!reader.Read(4).connected && closeCount == 1);
    assert(!reader.Read(5).connected && openCount == 1);
    reading = 1;
    assert(reader.Read(504).connected && openCount == 2);
    reader.Stop();
    assert(closeCount == 2);

    // Kabuki-style portable focus lease: the platform setter is mocked.
    struct MockFocus
    {
        Focus::Snapshot current{100, 100};
        bool readable = true, apply = true;
        int rc = 0, calls = 0;
    } focus;

    Focus::Lease lease({&focus,
                        [](void* ctx, Focus::Snapshot& s)
                        {
                            auto& f = *static_cast<MockFocus*>(ctx);
                            s = f.current;
                            return f.readable;
                        },
                        [](void* ctx, int app)
                        {
                            auto& f = *static_cast<MockFocus*>(ctx);
                            ++f.calls;
                            if (f.apply)
                                f.current.controller = app;
                            return f.rc;
                        },
                        10});
    assert(lease.Acquire() && lease.Pending() && lease.Verify());
    assert(focus.current.controller == 10 && focus.calls == 1);
    assert(lease.Release() && focus.current.controller == 100 && focus.calls == 2);
    // An IPC error that actually changed ownership must restore it.
    focus.rc = -1;
    assert(!lease.Acquire() && !lease.Pending() && focus.current.controller == 100);
    focus.rc = 0;
    assert(lease.Acquire());
    // An uncertain read never authorizes a blind restore.
    focus.readable = false;
    const int calls = focus.calls;
    assert(!lease.Release() && lease.Pending() && focus.calls == calls);
    focus.readable = true;
    focus.apply = false;
    assert(!lease.Release() && lease.Pending());
    focus.apply = true;
    assert(lease.Release() && focus.current.controller == 100);
    assert(lease.Acquire());
    // If another system UI/app took focus, relinquish rather than steal.
    focus.current = {200, 200};
    const int externalCalls = focus.calls;
    assert(!lease.Verify() && lease.Release() && focus.calls == externalCalls);
    focus.current = {200, 10}; // ShellUI already owns controller
    assert(!lease.Acquire() && focus.calls == externalCalls);
    focus.current = {200, 300}; // do not assume controller owner == visible app
    assert(lease.Acquire() && focus.current.controller == 10);
    assert(lease.Release() && focus.current.controller == 300);
    std::cout
        << "PASS: guarded focus lease, failed IPC recovery, read-back, restoration retry and external focus changes\n";
    // Boot evidence: no cleanup solely on timeout, unavailable identity,
    // invalid/legacy record, or increasing uptime on the same kernel session.
    Lifecycle::Stamp previous{}, current{};
    previous.bootTag = Lifecycle::BootTag(0xffffffff80000000ULL);
    previous.uptimeMs = 60000;
    previous = Lifecycle::Seal(previous);
    current = previous;
    current.uptimeMs = 65000;
    current = Lifecycle::Seal(current);
    assert(Lifecycle::Valid(previous) && previous.bootTag != 0);
    assert(!Lifecycle::NewBoot(previous, current));
    current.uptimeMs = 59500;
    current = Lifecycle::Seal(current);
    assert(!Lifecycle::NewBoot(previous, current)); // conservative tolerance
    current.uptimeMs = 1000;
    current = Lifecycle::Seal(current);
    assert(Lifecycle::NewBoot(previous, current));
    current = previous;
    current.uptimeMs = 100000;
    current.bootTag = Lifecycle::BootTag(0xffffffff81000000ULL);
    current = Lifecycle::Seal(current);
    assert(Lifecycle::NewBoot(previous, current)); // later uptime after a different boot
    current.bootTag = 0;
    current = Lifecycle::Seal(current);
    assert(!Lifecycle::NewBoot(previous, current));
    current.uptimeMs = 1000;
    current = Lifecycle::Seal(current);
    assert(Lifecycle::NewBoot(previous, current));
    current.bootTag = 42;
    assert(!Lifecycle::NewBoot(previous, current)); // corrupted record
    current.bootTag = 0;
    current = Lifecycle::Seal(current);
    previous.version = 0;
    assert(!Lifecycle::NewBoot(previous, current));
    previous.version = 1;
    previous.magic = 0;
    assert(!Lifecycle::NewBoot(previous, current));
    previous = Lifecycle::Stamp{};
    assert(!Lifecycle::NewBoot(previous, current));
    assert(Lifecycle::BootTag(0) == 0 && Lifecycle::BootTag(0x400000) == 0);
    std::cout << "PASS: boot-scoped attempt records, monotonic rollback, missing/corrupt records, abandoned session "
                 "cleanup\n";
    std::cout << "PASS: input snapshot validation, edge/chord detection, menu state, opt-in lifetime, handle ownership "
                 "and recovery\n";
    std::cout << "PASS: client frame validation, resident session, hide/show, reconnect, scene retry, cleanup, "
                 "malformed requests and stale ACKs\n";
    std::cout << "PASS: reusable draw API, cached updates, arbitrary RGBA PNGs, validation, ordering, scene change, "
                 "cleanup, bounded capacity\n";
}
