#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <map>
#include <string>

// Minimal UI translation layer. English is the default (and the key); other
// languages are looked up in a table. Unknown strings fall back to English.
namespace a2d::i18n
{
    enum class Lang { en = 0, ptBR = 1 };

    inline std::atomic<int>& langStore() noexcept
    {
        static std::atomic<int> l { (int) Lang::en };
        return l;
    }

    inline Lang getLanguage() noexcept { return (Lang) langStore().load(); }
    inline void setLanguage (Lang l) noexcept { langStore().store ((int) l); }

    inline const std::map<std::string, std::string>& ptBRTable()
    {
        static const std::map<std::string, std::string> t = {
            // header / panels
            { "plugin", "plugin" },
            { "SOURCE", "FONTE" },
            { "OUTPUT", "SA\303\215DA" },
            { "Language", "Idioma" },
            // source row
            { "Choose an application...", "Escolha um aplicativo..." },
            { "None", "Nenhuma" },
            { "Whole system (except this program)", "Todo o sistema (exceto este programa)" },
            { "Playing now", "Tocando agora" },
            { "Open programs", "Programas abertos" },
            { "(not running)", "(n\303\243o est\303\241 aberto)" },
            { "System", "Sistema" },
            { "Refresh", "Atualizar" },
            { "Mute original", "Silenciar original" },
            { "Mix track input", "Mixar entrada da pista" },
            { "Bypass effects", "Bypass efeitos" },
            { "Buffer", "Buffer" },
            { "Input gain", "Ganho entrada" },
            { "Application whose audio will be captured (includes child processes, e.g. browser tabs).",
              "Aplicativo cujo \303\241udio ser\303\241 capturado (inclui os processos filhos, ex.: abas do navegador)." },
            { "Lowers the app to -100 dB in the Windows mixer (you only hear the processed version) "
              "and compensates the gain in here. The original volume is restored when turned off or closed.",
              "Abaixa o app para -100 dB no mixer do Windows (voc\303\252 s\303\263 ouve a vers\303\243o processada) "
              "e compensa o ganho aqui dentro. O volume original \303\251 restaurado ao desligar/fechar." },
            { "Adds the audio arriving on the track to the captured audio. Off: app only.",
              "Soma o \303\241udio que chega na pista com o \303\241udio capturado. Desligado: s\303\263 o app." },
            { "Capture buffer headroom. Lower = less delay; higher = more stable.",
              "Folga do buffer de captura. Menor = menos atraso; maior = mais est\303\241vel." },
            { "standalone", "standalone" },
            { "drift", "drift" },
            { "dropouts", "falhas" },
            { "original muted", "original silenciado" },
            { "peak protection", "prote\303\247\303\243o de pico" },
            // EQ
            { "EQUALIZER", "EQUALIZADOR" },
            { "Low cut", "Corte grave" },
            { "Low Hz", "Grave Hz" },
            { "Low", "Grave" },
            { "Low-mid Hz", "Med-grave Hz" },
            { "Low-mid", "Med-grave" },
            { "High-mid Hz", "Med-agudo Hz" },
            { "High-mid", "Med-agudo" },
            { "High Hz", "Agudo Hz" },
            { "High", "Agudo" },
            // dynamics / ambience / output
            { "COMPRESSOR", "COMPRESSOR" },
            { "AMBIENCE", "AMBI\303\212NCIA" },
            { "Limiter", "Limiter" },
            { "Size", "Tamanho" },
            { "Damp", "Abafar" },
            { "Width", "Largura" },
            { "Stereo", "Est\303\251reo" },
            { "Output", "Sa\303\255da" },
            // controller status
            { "No source selected", "Nenhuma fonte selecionada" },
            { "Waiting for %s to open...", "Aguardando %s abrir..." },
            { "Capturing %s (PID %d)", "Capturando %s (PID %d)" },
            { "Capturing the whole system (except this program)", "Capturando todo o sistema (exceto este programa)" },
            { "Error: %s", "Erro: %s" },
            { "Starting capture...", "Iniciando captura..." },
        };
        return t;
    }

    // Translate a UI string (the English text is the key).
    inline juce::String tr (const char* en)
    {
        if (getLanguage() == Lang::ptBR)
        {
            const auto& t = ptBRTable();
            if (auto it = t.find (en); it != t.end())
                return juce::String (juce::CharPointer_UTF8 (it->second.c_str()));
        }
        return juce::String (juce::CharPointer_UTF8 (en));
    }

    inline Lang langFromCode (const juce::String& code) noexcept
    {
        return code.startsWithIgnoreCase ("pt") ? Lang::ptBR : Lang::en;
    }
    inline const char* langCode (Lang l) noexcept { return l == Lang::ptBR ? "pt-BR" : "en"; }
}

namespace a2d { using i18n::tr; }
