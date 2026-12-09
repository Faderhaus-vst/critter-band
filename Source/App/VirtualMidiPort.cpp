// Eigene Übersetzungseinheit ohne JUCE: C++/WinRT braucht C++20 und eigene Windows-Header.

#include "VirtualMidiPort.h"

#if HB_WITH_MIDI2

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Midi2.h>
#include <winrt/Windows.Devices.Midi2.Enumeration.h>
#include <winrt/Windows.Devices.Midi2.Transports.Virtual.h>

#pragma comment(lib, "windowsapp.lib")

namespace midi2 = winrt::Windows::Devices::Midi2;
namespace midi2enum = winrt::Windows::Devices::Midi2::Enumeration;
namespace midi2virtual = winrt::Windows::Devices::Midi2::Transports::Virtual;

namespace hb
{
namespace
{
    // Windows MIDI Services (die Schnittstelle) gibt es ab Windows 11 25H2 (Build 26200)
    unsigned long windowsBuild()
    {
        using RtlGetVersionProc = LONG (WINAPI*) (PRTL_OSVERSIONINFOW);
        auto proc = reinterpret_cast<RtlGetVersionProc> (::GetProcAddress (::GetModuleHandleW (L"ntdll.dll"), "RtlGetVersion"));
        RTL_OSVERSIONINFOW info {};
        info.dwOSVersionInfoSize = sizeof (info);
        return proc != nullptr && proc (&info) == 0 ? info.dwBuildNumber : 0;
    }

    void trace (const char* step)
    {
        if (::GetEnvironmentVariableA ("HB_MIDI_TRACE", nullptr, 0) > 0)
            std::fprintf (stderr, "  [midi2] %s\n", step);
    }

    std::string narrow (const winrt::hstring& s)
    {
        return winrt::to_string (s);
    }
}

struct VirtualMidiPort::Impl
{
    midi2::MidiSession session { nullptr };
    midi2::MidiEndpointConnection connection { nullptr };
    midi2virtual::MidiVirtualDevice device { nullptr };
};

VirtualMidiPort::VirtualMidiPort() : impl (std::make_unique<Impl>()) {}
VirtualMidiPort::~VirtualMidiPort() { close(); }

bool VirtualMidiPort::isCompiledIn() noexcept { return true; }

std::string VirtualMidiPort::describeEndpoints()
{
    std::string out;
    try
    {
        winrt::init_apartment (winrt::apartment_type::multi_threaded);
    }
    catch (...) {}

    try
    {
        for (const auto& e : midi2enum::MidiEndpointDeviceInformation::FindAll (midi2enum::MidiEndpointDeviceInformationSortOrder::Name,
                                                                                 midi2enum::MidiEndpointDeviceInformationFilters::AllStandardEndpoints
                                                                                 | midi2enum::MidiEndpointDeviceInformationFilters::VirtualDeviceResponder))
            out += narrow (e.Name()) + " (purpose " + std::to_string ((int) e.EndpointPurpose()) + ") " + narrow (e.EndpointDeviceId()) + "\n";
    }
    catch (const winrt::hresult_error& e)
    {
        out += "error: " + narrow (e.message()) + "\n";
    }
    return out;
}

bool VirtualMidiPort::isOpen() const noexcept
{
    return impl->connection != nullptr;
}

bool VirtualMidiPort::open (const std::wstring& name, std::string& error)
{
    close();

    if (windowsBuild() < 26200)
    {
        error = "Windows MIDI Services needs Windows 11 25H2 or later";
        return false;
    }

    try
    {
        winrt::init_apartment (winrt::apartment_type::multi_threaded);
    }
    catch (...) {}   // Thread ist schon initialisiert

    try
    {
        trace ("EnsureServiceAvailable");
        if (! midi2::MidiApi::EnsureServiceAvailable())
        {
            error = "the Windows MIDI service is not available (legacy MIDI mode or service turned off)";
            return false;
        }

        trace ("MidiSession::Create");
        impl->session = midi2::MidiSession::Create (L"Critter Band");
        if (impl->session == nullptr)
        {
            error = "could not create a MIDI session";
            return false;
        }

        midi2enum::MidiDeclaredEndpointInfo info;
        info.Name (name);
        // je Programmstart eindeutig: ein abgestürzter Lauf hinterlässt sonst ein Gerät mit derselben Kennung
        info.ProductInstanceId (winrt::hstring (L"PB-Hummingbird-") + winrt::to_hstring ((uint32_t) ::GetCurrentProcessId()));
        info.HasStaticFunctionBlocks (true);
        info.DeclaredFunctionBlockCount (1);   // ohne die Zahl gibt es keine Gruppe und damit keinen MIDI-1.0-Port
        info.SupportsMidi10Protocol (true);
        info.SupportsMidi20Protocol (false);
        info.SupportsReceivingJitterReductionTimestamps (false);
        info.SupportsSendingJitterReductionTimestamps (false);
        info.SpecificationVersionMajor (1);
        info.SpecificationVersionMinor (1);

        midi2virtual::MidiVirtualDeviceCreationConfig config (name, L"Critter Band: singing, chords and beatbox as MIDI", L"Faderhaus", info);

        // Ein Block, der nur sendet (Gerät -> Programme): für FL ein MIDI-Eingang
        midi2enum::MidiFunctionBlock block;
        block.Number (0);
        block.IsActive (true);
        block.Name (L"Out");
        block.FirstGroup (midi2::MidiGroup (static_cast<uint8_t> (0)));
        block.GroupCount (1);
        block.Direction (midi2enum::MidiFunctionBlockDirection::BlockOutput);
        block.RepresentsMidi10Connection (midi2enum::MidiFunctionBlockRepresentsMidi10Connection::YesBandwidthUnrestricted);
        config.FunctionBlocks().Append (block);

        trace ("CreateVirtualDevice");
        impl->device = midi2virtual::MidiVirtualDeviceManager::CreateVirtualDevice (config);
        if (impl->device == nullptr)
        {
            error = "could not create the virtual MIDI device (is Critter Band already running?)";
            close();
            return false;
        }

        trace ("CreateEndpointConnection");
        impl->connection = impl->session.CreateEndpointConnection (impl->device.DeviceEndpointDeviceId());
        if (impl->connection == nullptr)
        {
            error = "could not connect to the virtual MIDI device";
            close();
            return false;
        }

        trace ("AddMessageProcessingPlugin");
        if (impl->connection.AddMessageProcessingPlugin (impl->device) != midi2::MidiMessageProcessingPluginAddResult::Succeeded)
        {
            error = "could not attach the virtual MIDI device";
            close();
            return false;
        }

        trace ("Open");
        if (! impl->connection.Open())
        {
            error = "could not open the virtual MIDI device";
            close();
            return false;
        }

        trace ("open done");
        return true;
    }
    catch (const winrt::hresult_error& e)
    {
        error = "Windows MIDI Services: " + narrow (e.message());
        if (e.code() == REGDB_E_CLASSNOTREG)
            error = "Windows.Devices.Midi2.dll is missing next to Critter Band.exe";
    }
    catch (...)
    {
        error = "Windows MIDI Services: unknown error";
    }

    close();
    return false;
}

void VirtualMidiPort::close()
{
    try
    {
        if (impl->session != nullptr && impl->connection != nullptr)
            impl->session.DisconnectEndpointConnection (impl->connection.ConnectionId());
        if (impl->session != nullptr)
            impl->session.Close();
    }
    catch (...) {}

    impl->connection = nullptr;
    impl->device = nullptr;
    impl->session = nullptr;
}

bool VirtualMidiPort::send (uint8_t status, uint8_t data1, uint8_t data2)
{
    if (impl->connection == nullptr)
        return false;

    // UMP Typ 2 (MIDI-1.0-Kanalnachricht), Gruppe 0
    const uint32_t word = (0x2u << 28) | (uint32_t (status) << 16) | (uint32_t (data1 & 0x7f) << 8) | uint32_t (data2 & 0x7f);

    try
    {
        const auto result = impl->connection.SendSingleMessageWords (midi2::MidiClock::TimestampConstantSendImmediately(), word);
        return (static_cast<uint32_t> (result) & 0x80000000u) != 0;
    }
    catch (...)
    {
        return false;
    }
}
}

#else

namespace hb
{
struct VirtualMidiPort::Impl {};
VirtualMidiPort::VirtualMidiPort() : impl (std::make_unique<Impl>()) {}
VirtualMidiPort::~VirtualMidiPort() = default;
bool VirtualMidiPort::isCompiledIn() noexcept { return false; }
std::string VirtualMidiPort::describeEndpoints() { return {}; }
bool VirtualMidiPort::isOpen() const noexcept { return false; }
bool VirtualMidiPort::open (const std::wstring&, std::string& error) { error = "built without Windows MIDI Services"; return false; }
void VirtualMidiPort::close() {}
bool VirtualMidiPort::send (uint8_t, uint8_t, uint8_t) { return false; }
}

#endif
