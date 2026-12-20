// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Public overlay interface and native rendering backend.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

#pragma once

// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstddef>
#include <cstdint>

namespace NF::Overlay
{
    inline constexpr const char* Version = "0.3.0";
    inline constexpr unsigned MaxCommands = 128;
    inline constexpr unsigned MaxIdBytes = 47;
    inline constexpr unsigned MaxTextBytes = 255;

    struct Color
    {
        std::uint8_t r = 255, g = 255, b = 255, a = 255;
        constexpr bool operator==(const Color&) const = default;
    };

    enum class Error
    {
        None,
        FrameAlreadyOpen,
        FrameNotOpen,
        InvalidArgument,
        DuplicateId,
        CapacityExceeded,
        RuntimeUnavailable,
        SceneUnavailable,
        NativeCallFailed,
        CleanupPending,
        NotInitialized,
        UnsupportedFirmware,
        HostUnavailable,
        ClientBusy,
        TransportFailed,
        ProtocolError,
        FocusUnavailable,
        FocusCleanupPending,
        DismissedByPS,
        DismissedByShare
    };

    // Digital DualSense button masks. Input reading is opt-in.
    enum Button : std::uint32_t
    {
        Share = 0x1,
        L3 = 0x2,
        R3 = 0x4,
        Options = 0x8,
        Up = 0x10,
        Right = 0x20,
        Down = 0x40,
        Left = 0x80,
        L2 = 0x100,
        R2 = 0x200,
        L1 = 0x400,
        R1 = 0x800,
        Triangle = 0x1000,
        Circle = 0x2000,
        Cross = 0x4000,
        Square = 0x8000,
        PS = 0x10000,
        TouchPad = 0x100000
    };

    struct InputState
    {
        std::uint32_t buttons = 0, pressed = 0, released = 0;
        bool connected = false;

        bool IsDown(std::uint32_t mask) const
        {
            return connected && mask && (buttons & mask) == mask;
        }

        bool WasPressed(std::uint32_t mask) const
        {
            return connected && (pressed & mask) != 0;
        }

        bool ChordPressed(std::uint32_t mask) const
        {
            return IsDown(mask) && WasPressed(mask);
        }

        // For applications that own their input dispatch only. This does not
        // affect independent games or the PS5 system's controller routing.
        void Consume(std::uint32_t mask)
        {
            buttons &= ~mask;
            pressed &= ~mask;
            released &= ~mask;
        }
    };

    // First call enables the host reader. In capture mode PS/Create hides
    // the menu and returns false with DismissedByPS or DismissedByShare.
    bool PollInput(InputState& input);
    // Opt-in native controller focus; supporting game scenes only.
    // Enable before drawing. Visibility changes acquire/release the lease.
    bool SetInputCapture(bool enabled);
    bool HasInputCapture();

    // Consumer lifecycle: one client and one calling thread at a time.
    // Reuse a confirmed resident host, clean abandoned widgets, or recover
    // stale runtime state when a new boot is verified.
    bool Initialize();
    bool Show();      // Re-display the last submitted non-empty frame.
    bool Hide();      // Remove widgets, retaining the last frame for Show().
    bool IsVisible(); // Ask the host whether it last attached the widgets.

    // Frame submission. The advanced native-backend build instead calls these
    // on an existing Mono-attached ShellUI UI thread.
    bool BeginFrame();
    bool DrawRect(const char* id, float x, float y, float width, float height, Color color);
    bool DrawText(const char* id, float x, float y, const char* text, int size = 20, Color color = {});
    bool EndFrame();
    void CancelFrame();

    // Remove all owned widgets and release their managed handles. The
    // standalone client also attempts this on normal process return/exit.
    // If false, the host must keep the callback alive and retry on that UI thread.
    bool Shutdown();
    Error GetLastError();
    const char* GetErrorString(Error error);
}

// Define in exactly ONE dedicated translation unit, or compile src/ps5-overlay.cpp.
#ifdef PS5_OVERLAY_IMPLEMENTATION
/* Native PUI rendering subset, adapted from Phantom Blade Zero v1.0.0
 * and its Common FPS v1.2.1 snapshot.
 * Copyright (C) 2026 porhe911
 * Modifications Copyright (C) 2026 khalifa007 (SimpleFPS), erickdavestech
 * SPDX-License-Identifier: GPL-3.0-or-later
 * See LICENSE and README.md for attribution and the host boundary.
 */
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

// These Mono symbols must be supplied by the native renderer host.
struct MonoDomain;
struct MonoAssembly;
struct MonoImage;
struct MonoClass;
struct MonoMethod;
struct MonoProperty;
struct MonoObject;
struct MonoType;
struct MonoMethodSignature;
struct MonoArray;
struct MonoString;

extern "C"
{
    MonoDomain* mono_domain_get();
    MonoAssembly* mono_domain_assembly_open(MonoDomain*, const char*);
    MonoImage* mono_assembly_get_image(MonoAssembly*);
    MonoClass* mono_class_from_name(MonoImage*, const char*, const char*);
    MonoMethod* mono_class_get_method_from_name(MonoClass*, const char*, int);
    MonoProperty* mono_class_get_property_from_name(MonoClass*, const char*);
    MonoMethod* mono_property_get_get_method(MonoProperty*);
    MonoMethod* mono_property_get_set_method(MonoProperty*);
    MonoObject* mono_runtime_invoke(MonoMethod*, void*, void**, MonoObject**);
    MonoString* mono_string_new(MonoDomain*, const char*);
    MonoObject* mono_object_new(MonoDomain*, MonoClass*);
    void* mono_object_unbox(MonoObject*);
    void* mono_compile_method(MonoMethod*);
    std::uint32_t mono_gchandle_new(MonoObject*, int);
    MonoObject* mono_gchandle_get_target(std::uint32_t);
    void mono_gchandle_free(std::uint32_t);
    MonoMethod* mono_class_get_methods(MonoClass*, void**);
    const char* mono_method_get_name(MonoMethod*);
    MonoMethodSignature* mono_method_signature(MonoMethod*);
    unsigned mono_signature_get_param_count(MonoMethodSignature*);
    MonoType* mono_signature_get_params(MonoMethodSignature*, void**);
    int mono_type_get_type(MonoType*);
    char* mono_type_get_name(MonoType*);
    void mono_free(void*);
    MonoClass* mono_get_byte_class();
    MonoArray* mono_array_new(MonoDomain*, MonoClass*, std::uintptr_t);
    char* mono_array_addr_with_size(MonoArray*, int, std::uintptr_t);
}

namespace NF::Overlay
{
    namespace
    {
        // Pin managed objects whenever they outlive a call or allocations can occur.
        using Handle = std::uint32_t;

        MonoObject* Target(Handle h)
        {
            return h ? mono_gchandle_get_target(h) : nullptr;
        }

        void Free(Handle& h)
        {
            if (h)
                mono_gchandle_free(h);
            h = 0;
        }

        struct Pin
        {
            Handle handle = 0;

            explicit Pin(MonoObject* value) : handle(value ? mono_gchandle_new(value, 1) : 0) {}

            ~Pin()
            {
                Free(handle);
            }

            Pin(const Pin&) = delete;
            Pin& operator=(const Pin&) = delete;

            MonoObject* Get() const
            {
                return Target(handle);
            }

            Handle Release()
            {
                auto h = handle;
                handle = 0;
                return h;
            }
        };

        // Native managed assembly and cached method bindings.
        constexpr const char* Pui = "/system_ex/common_ex/lib/Sce.PlayStation.PUI.dll";
        constexpr const char* App = "/system_ex/common_ex/lib/Sce.Vsh.ShellUI.AppSystem.dll";
        constexpr const char* Core = "/system_ex/common_ex/lib/Sce.PlayStation.Core.dll";
        constexpr const char* UI2 = "Sce.PlayStation.PUI.UI2";

        MonoDomain* domain = nullptr;
        MonoImage* pui = nullptr;
        MonoClass *widget = nullptr, *label = nullptr, *imageBox = nullptr;
        MonoClass *font = nullptr, *color = nullptr, *texture = nullptr, *imageAsset = nullptr;
        MonoMethod *findScene = nullptr, *getRoot = nullptr, *append = nullptr, *remove = nullptr;
        MonoMethod *textureCtor = nullptr, *assetCtor = nullptr;

        enum class Kind
        {
            Rect,
            Text
        };

        struct Command
        {
            Kind kind = Kind::Rect;
            char id[MaxIdBytes + 1] = {};
            char text[MaxTextBytes + 1] = {};
            float x = 0, y = 0, w = 0, h = 0;
            Color rgba = {};
            int size = 0;
        };

        struct List
        {
            Command commands[MaxCommands] = {};
            unsigned count = 0;
        };

        // Pending frame commands are separate from the currently attached widgets.
        List pending{}, applied{};
        Handle root = 0;
        Handle widgets[MaxCommands] = {};
        bool initialized = false, cleanupPending = false, frameOpen = false;
        Error lastError = Error::None, frameError = Error::None;

        bool Fail(Error error)
        {
            lastError = error;
            return false;
        }

        // Managed runtime lookup and invocation helpers.
        MonoImage* OpenImage(const char* path)
        {
            auto assembly = mono_domain_assembly_open(domain, path);
            return assembly ? mono_assembly_get_image(assembly) : nullptr;
        }

        MonoMethod* Method(MonoClass* c, const char* name, int n)
        {
            return c ? mono_class_get_method_from_name(c, name, n) : nullptr;
        }

        MonoMethod* Property(MonoClass* c, const char* name, bool setter)
        {
            auto property = c ? mono_class_get_property_from_name(c, name) : nullptr;
            if (!property)
                return nullptr;
            return setter ? mono_property_get_set_method(property) : mono_property_get_get_method(property);
        }

        bool Invoke(MonoMethod* method, MonoObject* object, void** args = nullptr, MonoObject** result = nullptr)
        {
            if (!method)
                return false;
            MonoObject* exception = nullptr;
            auto value = mono_runtime_invoke(method, object, args, &exception);
            if (result)
                *result = value;
            return exception == nullptr;
        }

        template <typename T> bool Set(MonoClass* c, MonoObject* object, const char* property, T value)
        {
            // Mono invocation expects scalar/value-type arguments by address.
            void* args[] = {&value};
            return object && Invoke(Property(c, property, true), object, args);
        }

        bool SetObject(MonoClass* c, MonoObject* object, const char* property, void* value)
        {
            // Reference types are passed directly; boxed structs use their unboxed storage.
            void* args[] = {value};
            return object && value && Invoke(Property(c, property, true), object, args);
        }

        bool SetText(MonoClass* c, MonoObject* object, const char* property, const char* value)
        {
            Pin str(reinterpret_cast<MonoObject*>(mono_string_new(domain, value)));
            return SetObject(c, object, property, str.Get());
        }

        // Find the exact constructors used by the reference's memory-image path.
        MonoMethod* ImageConstructor(MonoClass* c, bool bytes)
        {
            if (!c)
                return nullptr;
            void* it = nullptr;
            while (auto m = mono_class_get_methods(c, &it))
            {
                if (std::strcmp(mono_method_get_name(m), ".ctor"))
                    continue;
                auto sig = mono_method_signature(m);
                if (!sig || mono_signature_get_param_count(sig) != (bytes ? 2u : 1u))
                    continue;
                void* params = nullptr;
                auto type = mono_signature_get_params(sig, &params);
                if (!type)
                    continue;
                if (bytes && mono_type_get_type(type) == 0x1d)
                    return m;
                if (!bytes)
                {
                    char* name = mono_type_get_name(type);
                    bool match = name && !std::strcmp(name, "Sce.PlayStation.Core.Graphics.Texture");
                    if (name)
                        mono_free(name);
                    if (match)
                        return m;
                }
            }
            return nullptr;
        }

        bool InitializeNative()
        {
            // This must already be a Mono-attached ShellUI UI thread.
            domain = mono_domain_get();
            if (!domain)
                return false;
            pui = OpenImage(Pui);
            auto app = OpenImage(App);
            auto core = OpenImage(Core);
            if (!pui || !app || !core)
                return false;

            widget = mono_class_from_name(pui, UI2, "Widget");
            label = mono_class_from_name(pui, UI2, "Label");
            imageBox = mono_class_from_name(pui, UI2, "ImageBox");
            font = mono_class_from_name(pui, UI2, "UIFont");
            color = mono_class_from_name(pui, "Sce.PlayStation.PUI", "UIColor");
            texture = mono_class_from_name(core, "Sce.PlayStation.Core.Graphics", "Texture2D");
            imageAsset = mono_class_from_name(pui, "Sce.PlayStation.PUI", "ImageAsset");
            auto scene = mono_class_from_name(pui, UI2, "Scene");
            auto layers = mono_class_from_name(app, "Sce.Vsh.ShellUI.AppSystem", "LayerManager");
            findScene = Method(layers, "FindContainerSceneByPath", 1);
            getRoot = Property(scene, "RootWidget", false);
            append = Method(widget, "AppendChild", 1);
            remove = Method(widget, "RemoveFromParent", 0);
            textureCtor = ImageConstructor(texture, true);
            assetCtor = ImageConstructor(imageAsset, false);

            return initialized = label && imageBox && font && color && findScene && getRoot && append && remove &&
                                 textureCtor && assetCtor;
        }

        // RemoveFromParent must run on the same UI thread as AppendChild.
        bool Clear()
        {
            bool ok = true;
            for (auto& h : widgets)
            {
                if (!h)
                    continue;
                auto child = Target(h);
                if (child && !Invoke(remove, child))
                {
                    ok = false;
                    continue;
                }
                Free(h);
            }
            if (ok)
                Free(root);
            if (ok)
                applied.count = 0;
            cleanupPending = !ok;
            return ok;
        }

        MonoObject* CurrentRoot()
        {
            Pin path(reinterpret_cast<MonoObject*>(mono_string_new(domain, "Game")));
            if (!path.Get())
                return nullptr;
            void* args[] = {path.Get()};
            MonoObject* scene = nullptr;
            if (!Invoke(findScene, nullptr, args, &scene))
                return nullptr;
            Pin pinnedScene(scene);
            MonoObject* result = nullptr;
            if (!pinnedScene.Get() || !Invoke(getRoot, pinnedScene.Get(), nullptr, &result))
                return nullptr;
            return result;
        }

        bool Geometry(MonoClass* c, MonoObject* o, float x, float y)
        {
            return Set(c, o, "X", x) && Set(c, o, "Y", y);
        }

        // Build a tiny lossless RGBA PNG with one uncompressed DEFLATE block.
        // PUI's native Texture2D constructor decodes it; no external image library.
        std::array<std::uint8_t, 1108> SolidPng(Color rgba)
        {
            constexpr unsigned rawSize = 16 * (1 + 16 * 4);
            std::array<std::uint8_t, rawSize + 11> z{};
            z[0] = 0x78;
            z[1] = 0x01;
            z[2] = 0x01;
            z[3] = rawSize & 255;
            z[4] = rawSize >> 8;
            z[5] = (~rawSize) & 255;
            z[6] = ((~rawSize) >> 8) & 255;
            unsigned at = 7;
            std::uint32_t a = 1, b = 0;
            auto rawByte = [&](std::uint8_t v)
            {
                z[at++] = v;
                a = (a + v) % 65521;
                b = (b + a) % 65521;
            };
            for (unsigned y = 0; y < 16; ++y)
            {
                rawByte(0); // PNG filter: None
                for (unsigned x = 0; x < 16; ++x)
                {
                    rawByte(rgba.r);
                    rawByte(rgba.g);
                    rawByte(rgba.b);
                    rawByte(rgba.a);
                }
            }
            std::uint32_t adler = (b << 16) | a;
            for (int shift = 24; shift >= 0; shift -= 8)
                z[at++] = static_cast<std::uint8_t>(adler >> shift);

            std::array<std::uint8_t, 1108> png{};
            const std::uint8_t signature[] = {137, 80, 78, 71, 13, 10, 26, 10};
            std::memcpy(png.data(), signature, sizeof signature);
            unsigned pos = sizeof signature;
            auto put32 = [&](std::uint32_t v)
            {
                for (int shift = 24; shift >= 0; shift -= 8)
                    png[pos++] = static_cast<std::uint8_t>(v >> shift);
            };
            auto chunk = [&](const char* type, const std::uint8_t* data, unsigned length)
            {
                put32(length);
                unsigned start = pos;
                std::memcpy(png.data() + pos, type, 4);
                pos += 4;
                if (length)
                {
                    std::memcpy(png.data() + pos, data, length);
                    pos += length;
                }
                std::uint32_t crc = 0xffffffffu;
                for (unsigned i = start; i < pos; ++i)
                {
                    crc ^= png[i];
                    for (int bit = 0; bit < 8; ++bit)
                        crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
                }
                put32(crc ^ 0xffffffffu);
            };
            constexpr std::uint8_t ihdr[] = {0, 0, 0, 16, 0, 0, 0, 16, 8, 6, 0, 0, 0};
            chunk("IHDR", ihdr, sizeof ihdr);
            chunk("IDAT", z.data(), static_cast<unsigned>(z.size()));
            chunk("IEND", nullptr, 0);
            return png;
        }

        bool SetFontAndColor(MonoObject* object, int size, Color rgba)
        {
            Pin f(mono_object_new(domain, font));
            Pin c(mono_object_new(domain, color));
            auto fontStorage = f.Get() ? mono_object_unbox(f.Get()) : nullptr;
            auto colorStorage = c.Get() ? mono_object_unbox(c.Get()) : nullptr;
            auto fm = Method(font, ".ctor", 3);
            auto cm = Method(color, ".ctor", 4);
            auto fctor = fm ? mono_compile_method(fm) : nullptr;
            auto cctor = cm ? mono_compile_method(cm) : nullptr;
            if (!fontStorage || !colorStorage || !fctor || !cctor)
                return false;
            // Reference value-type constructor ABI.
            reinterpret_cast<void (*)(void*, int, int, int)>(fctor)(fontStorage, size, 0, 0);
            reinterpret_cast<void (*)(void*, float, float, float, float)>(cctor)(
                colorStorage, rgba.r / 255.0f, rgba.g / 255.0f, rgba.b / 255.0f, rgba.a / 255.0f);
            return SetObject(label, object, "Font", fontStorage) && SetObject(label, object, "TextColor", colorStorage);
        }

        bool AssignImage(MonoObject* box, Color rgba)
        {
            auto png = SolidPng(rgba);
            auto byteClass = mono_get_byte_class();
            if (!byteClass)
                return false;
            Pin array(reinterpret_cast<MonoObject*>(mono_array_new(domain, byteClass, png.size())));
            Pin tex(mono_object_new(domain, texture));
            Pin asset(mono_object_new(domain, imageAsset));
            if (!array.Get() || !tex.Get() || !asset.Get())
                return false;
            auto dst = mono_array_addr_with_size(reinterpret_cast<MonoArray*>(array.Get()), 1, 0);
            if (!dst)
                return false;
            std::memcpy(dst, png.data(), png.size());
            int mipmap = 0;
            void* textureArgs[] = {array.Get(), &mipmap};
            void* assetArgs[] = {tex.Get()};
            return Invoke(textureCtor, tex.Get(), textureArgs) && Invoke(assetCtor, asset.Get(), assetArgs) &&
                   SetObject(imageBox, box, "Image", asset.Get()) && Set(imageBox, box, "ImageScaleType", 1);
        }

        bool Create(unsigned slot, const Command& cmd)
        {
            auto cls = cmd.kind == Kind::Rect ? imageBox : label;
            Pin object(mono_object_new(domain, cls));
            auto o = object.Get();
            if (!o || !Invoke(Method(cls, ".ctor", 0), o))
                return false;

            char name[MaxIdBytes + 16] = {};
            std::snprintf(name, sizeof name, "nf_overlay_%s", cmd.id);
            if (!SetText(cls, o, "Name", name) || !Geometry(cls, o, cmd.x, cmd.y))
                return false;

            if (cmd.kind == Kind::Rect)
            {
                if (!Set(cls, o, "Width", cmd.w) || !Set(cls, o, "Height", cmd.h) || !AssignImage(o, cmd.rgba))
                    return false;
            }
            else
            {
                if (!SetText(cls, o, "Text", cmd.text) || !SetFontAndColor(o, cmd.size, cmd.rgba) ||
                    !Set(cls, o, "HorizontalAlignment", 0) || !Set(cls, o, "VerticalAlignment", 0) ||
                    !Set(cls, o, "FitWidthToText", true) || !Set(cls, o, "FitHeightToText", true))
                    return false;
            }
            void* args[] = {o};
            if (!Target(root) || !Invoke(append, Target(root), args))
                return false;
            widgets[slot] = object.Release();
            return true;
        }

        bool Update(unsigned slot, const Command& cmd, const Command& old)
        {
            auto o = Target(widgets[slot]);
            if (!o)
                return false;
            auto cls = cmd.kind == Kind::Rect ? imageBox : label;
            if (cmd.x != old.x && !Set(cls, o, "X", cmd.x))
                return false;
            if (cmd.y != old.y && !Set(cls, o, "Y", cmd.y))
                return false;
            if (cmd.kind == Kind::Rect)
            {
                if (cmd.w != old.w && !Set(cls, o, "Width", cmd.w))
                    return false;
                if (cmd.h != old.h && !Set(cls, o, "Height", cmd.h))
                    return false;
                if (cmd.rgba != old.rgba && !AssignImage(o, cmd.rgba))
                    return false;
            }
            else
            {
                if (std::strcmp(cmd.text, old.text) && !SetText(cls, o, "Text", cmd.text))
                    return false;
                if ((cmd.size != old.size || cmd.rgba != old.rgba) && !SetFontAndColor(o, cmd.size, cmd.rgba))
                    return false;
            }
            return true;
        }

        bool SameStructure()
        {
            if (pending.count != applied.count)
                return false;
            for (unsigned i = 0; i < pending.count; ++i)
            {
                auto& a = pending.commands[i];
                auto& b = applied.commands[i];
                if (a.kind != b.kind || std::strcmp(a.id, b.id))
                    return false;
            }
            return true;
        }

        bool Reject(Error error)
        {
            if (frameError == Error::None)
                frameError = error;
            return Fail(frameError);
        }

        bool ReadyToSubmit(const char* id, float x, float y)
        {
            if (!frameOpen)
                return Fail(Error::FrameNotOpen);
            if (frameError != Error::None)
                return Fail(frameError);
            if (!id || !*id || std::strlen(id) > MaxIdBytes || !std::isfinite(x) || !std::isfinite(y))
                return Reject(Error::InvalidArgument);
            if (pending.count == MaxCommands)
                return Reject(Error::CapacityExceeded);
            for (unsigned i = 0; i < pending.count; ++i)
                if (!std::strcmp(id, pending.commands[i].id))
                    return Reject(Error::DuplicateId);
            return true;
        }

        void Record(const char* id, Command command)
        {
            std::memcpy(command.id, id, std::strlen(id) + 1);
            pending.commands[pending.count++] = command;
        }
    }

    bool BeginFrame()
    {
        if (frameOpen)
            return Fail(Error::FrameAlreadyOpen);
        pending.count = 0;
        frameError = lastError = Error::None;
        frameOpen = true;
        return true;
    }

    bool DrawRect(const char* id, float x, float y, float width, float height, Color rgba)
    {
        if (!ReadyToSubmit(id, x, y))
            return false;
        if (!std::isfinite(width) || !std::isfinite(height) || width <= 0 || height <= 0)
            return Reject(Error::InvalidArgument);
        Command command{};
        command.kind = Kind::Rect;
        command.x = x;
        command.y = y;
        command.w = width;
        command.h = height;
        command.rgba = rgba;
        Record(id, command);
        return true;
    }

    bool DrawText(const char* id, float x, float y, const char* text, int size, Color rgba)
    {
        if (!ReadyToSubmit(id, x, y))
            return false;
        if (!text || std::strlen(text) > MaxTextBytes || size < 1 || size > 128)
            return Reject(Error::InvalidArgument);
        Command command{};
        command.kind = Kind::Text;
        command.x = x;
        command.y = y;
        command.rgba = rgba;
        command.size = size;
        std::memcpy(command.text, text, std::strlen(text) + 1);
        Record(id, command);
        return true;
    }

    void CancelFrame()
    {
        frameOpen = false;
        pending.count = 0;
        frameError = lastError = Error::None;
    }

    bool EndFrame()
    {
        if (!frameOpen)
            return Fail(Error::FrameNotOpen);
        frameOpen = false;
        if (frameError != Error::None)
            return Fail(frameError);
        if (cleanupPending && !Clear())
            return Fail(Error::CleanupPending);

        if (!pending.count)
        {
            if (!Clear())
                return Fail(Error::CleanupPending);
            lastError = Error::None;
            return true;
        }
        if (!initialized && !InitializeNative())
            return Fail(Error::RuntimeUnavailable);

        Pin sceneRoot(CurrentRoot());
        if (!sceneRoot.Get())
        {
            return Fail(Clear() ? Error::SceneUnavailable : Error::CleanupPending);
        }

        // Submission order is z-order. Rebuild if the root, IDs, kinds or order change.
        bool rebuild = sceneRoot.Get() != Target(root) || !SameStructure();
        if (rebuild)
        {
            if (!Clear())
                return Fail(Error::CleanupPending);
            root = sceneRoot.Release();
        }
        for (unsigned i = 0; i < pending.count; ++i)
        {
            bool ok = rebuild ? Create(i, pending.commands[i]) : Update(i, pending.commands[i], applied.commands[i]);
            if (!ok)
                return Fail(Clear() ? Error::NativeCallFailed : Error::CleanupPending);
        }
        applied.count = pending.count;
        for (unsigned i = 0; i < applied.count; ++i)
            applied.commands[i] = pending.commands[i];

        lastError = Error::None;
        return true;
    }

    bool Shutdown()
    {
        CancelFrame();
        if (!Clear())
            return Fail(Error::CleanupPending);
        initialized = false;
        return true;
    }

    Error GetLastError()
    {
        return lastError;
    }

    const char* GetErrorString(Error error)
    {
        switch (error)
        {
            case Error::None:
                return "No error";
            case Error::FrameAlreadyOpen:
                return "A frame is already open";
            case Error::FrameNotOpen:
                return "No frame is open";
            case Error::InvalidArgument:
                return "Invalid drawing argument";
            case Error::DuplicateId:
                return "Duplicate widget ID";
            case Error::CapacityExceeded:
                return "Draw command limit reached";
            case Error::RuntimeUnavailable:
                return "Mono/PUI runtime unavailable";
            case Error::SceneUnavailable:
                return "ShellUI Game scene unavailable";
            case Error::NativeCallFailed:
                return "PUI widget call failed";
            case Error::CleanupPending:
                return "Widget cleanup must be retried";
            case Error::NotInitialized:
                return "Overlay client is not initialized";
            case Error::UnsupportedFirmware:
                return "Firmware is outside the supported test family";
            case Error::HostUnavailable:
                return "Resident host could not be confirmed";
            case Error::ClientBusy:
                return "Another overlay client owns the session";
            case Error::TransportFailed:
                return "Local command transport failed or timed out";
            case Error::ProtocolError:
                return "Incompatible or malformed overlay message";
            case Error::FocusUnavailable:
                return "Controller focus could not be verified";
            case Error::FocusCleanupPending:
                return "Controller focus restoration pending";
            case Error::DismissedByPS:
                return "Menu dismissed by PS button";
            case Error::DismissedByShare:
                return "Menu dismissed by Create/Share button";
        }
        return "Unknown error";
    }
}
#endif // PS5_OVERLAY_IMPLEMENTATION
