#pragma once

/*
    Critter Band, Live (Hummingbird, Bee): senkrechte Klaviatur links in der Szene, wie in der Piano-Roll.
    Eine Taste je Halbton, Höhe aus der Bahn der Szene (wandert mit dem Folgen-Bereich): Skalentöne hell,
    Töne außerhalb der Skala dunkler, Notennamen an jedem C, klingende/gesungene Tasten leuchten in ihrer Farbe.
*/

#include <juce_gui_basics/juce_gui_basics.h>
#include "../Critter.h"
#include "Scales.h"
#include <functional>
#include <vector>

namespace cb
{
struct LiveKeyboard
{
    static constexpr float width = 40.0f;   // inklusive 4 px Abstand zur Szene

    struct Lit { int note; juce::Colour colour; };

    /** laneY: Mitte der Bahn eines Tons in px (Szenen-Koordinaten), low/high: sichtbarer Bereich. */
    static void paint (juce::Graphics& g, float height, const std::function<float (float)>& laneY, float low, float high,
                       int root, int scale, const std::vector<Lit>& lit)
    {
        using namespace juce;
        const float keyW = width - 4.0f;

        // Grund (zwischen den Tasten sichtbar)
        g.setColour (colour::keyBorder);
        g.fillRect (0.0f, 0.0f, keyW, height);

        for (int n = (int) std::floor (low) - 2; n <= (int) std::ceil (high) + 2; ++n)
        {
            const float top = laneY ((float) n + 0.5f), bottom = laneY ((float) n - 0.5f);
            if (bottom < 0.0f || top > height)
                continue;
            const auto key = Rectangle<float> (0.0f, top + 0.5f, keyW, jmax (1.0f, bottom - top - 1.0f));

            Colour litColour;
            bool on = false;
            for (const auto& l : lit)
                if (l.note == n)
                {
                    litColour = l.colour;
                    on = true;
                }

            const bool inScale = hb::scales::contains (n, root, scale);
            Path p;
            p.addRoundedRectangle (key.getX(), key.getY(), key.getWidth(), key.getHeight(), 3.0f, 3.0f, false, true, false, true);
            if (on)
            {
                for (int i = 3; i >= 1; --i)
                {
                    g.setColour (litColour.withAlpha (0.16f));
                    g.fillRoundedRectangle (key.expanded ((float) i * 1.5f, 0.0f).withRight (keyW + (float) i * 1.5f), 4.0f);
                }
                g.setColour (litColour);
            }
            else
                // Skala hell, sonst dunkler (dunkler Modus: Skala heller Grauton, sonst fast schwarz)
                g.setColour (inScale ? theme::pick (Colours::white, Colour (0xff4a4d53)) : theme::pick (Colour (0xffc9ced6), Colour (0xff1e1f22)));
            g.fillPath (p);

            const bool label = n % 12 == 0 || on;
            if (label && key.getHeight() >= 7.0f)
            {
                g.setColour (on ? Colour (0xff16181b) : theme::isDark() ? colour::text : n % 12 == 0 ? colour::muted : colour::muted2);
                g.setFont (font (jlimit (8.0f, 10.5f, key.getHeight() * 0.8f), Weight::bold));
                g.drawText (noteName (n), key.withTrimmedLeft (6.0f), Justification::centredLeft, false);
            }
        }
    }
};
}
