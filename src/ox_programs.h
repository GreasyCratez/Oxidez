// ox_programs.h - the factory programs. Program 0 is the parameters' own defaults. MIT, (c) 2026 GreasyCratez.
#pragma once

inline void Oxidez::programs()
{
    using namespace ox;
    prog("Init", {});
    // tape, gently
    prog("Kitchen Cassette", {{pWow, 40}, {pFlut, 30}, {pLow, 74}, {pHigh, 14}, {pComp, 45}, {pNoiseLvl, 30}, {pNoise, 25}, {pReverb, 56}});
    prog("Sunday Vinyl", {{pTrim, 46}, {pWow, 22}, {pFlut, 8}, {pDrop, 0}, {pCrinkle, 6}, {pNoise, 92}, {pNoiseLvl, 40}, {pLow, 80}, {pHigh, 18}, {pComp, 40}, {pReverb, 50}});
    prog("Slow Chorus", {{pMix, 50}, {pWow, 46}, {pWowRate, 62}, {pFlut, 6}, {pDrop, 0}, {pCrinkle, 0}, {pLow, 92}, {pNoiseLvl, 0}, {pReverb, 58}, {pDrift, 80}});
    prog("Warped Sunshine", {{pWow, 66}, {pWowRate, 30}, {pFlut, 18}, {pLow, 78}, {pReverb, 68}, {pDecay, 55}, {pDrift, 40}});
    prog("Worn Out Mix", {{pWow, 45}, {pFlut, 44}, {pDrop, 46}, {pCrinkle, 36}, {pDropRate, 50}, {pLow, 70}, {pHigh, 20}, {pDyn, 1}, {pComp, 40}, {pNoiseLvl, 34}});
    prog("Glue Deck", {{pWow, 10}, {pFlut, 10}, {pDrop, 0}, {pCrinkle, 0}, {pComp, 72}, {pLow, 92}, {pHigh, 4}, {pNoiseLvl, 8}, {pReverb, 50}, {pLowKeep, 60}});
    prog("Hot Stripe", {{pDyn, 1}, {pComp, 70}, {pLow, 86}, {pWow, 18}, {pFlut, 16}, {pReverb, 50}, {pTrim, 46}});
    prog("Telephone Booth", {{pLow, 56}, {pHigh, 46}, {pReso, 45}, {pDyn, 1}, {pComp, 55}, {pWow, 14}, {pNoiseLvl, 30}, {pReverb, 50}, {pTrim, 58}});
    prog("Under The Floor", {{pLow, 38}, {pReso, 55}, {pWow, 30}, {pComp, 50}, {pReverb, 60}, {pDecay, 40}, {pTrim, 56}});
    prog("Dust Jacket", {{pNoise, 60}, {pNoiseLvl, 46}, {pCrinkle, 30}, {pDrop, 24}, {pLow, 68}, {pHigh, 16}, {pComp, 44}});
    // rooms
    prog("Spring In A Box", {{pReverb, 18}, {pDecay, 8}, {pWow, 26}, {pLow, 80}});
    prog("Damp Stairwell", {{pReverb, 24}, {pDecay, 46}, {pWow, 36}, {pFlut, 14}, {pLow, 66}});
    prog("Cathedral Reel", {{pTrim, 82}, {pReverb, 82}, {pDecay, 80}, {pWow, 44}, {pLow, 74}, {pHigh, 18}, {pDuck, 30}});
    prog("Never Ends", {{pTrim, 100}, {pReverb, 80}, {pDecay, 98}, {pLow, 66}, {pHigh, 20}, {pDuck, 20}, {pWow, 28}, {pMix, 82}});
    // touch modes (press TOUCH for Carousel, Brake, Stutter and Rust)
    prog("Carousel Minor 9", {{pMode, float(Carousel)}, {pT1, 55}, {pT2, 62}, {pReverb, 72}, {pDecay, 60}, {pWow, 30}, {pPage, 3}});
    prog("Carousel Sevenths", {{pMode, float(Carousel)}, {pT1, 88}, {pT2, 30}, {pReverb, 68}, {pLow, 72}, {pPage, 3}});
    prog("Power Cut", {{pMode, float(Brake)}, {pT1, 62}, {pT2, 40}, {pLow, 84}, {pPage, 3}});
    prog("Quick Brake", {{pMode, float(Brake)}, {pT1, 22}, {pT2, 18}, {pWow, 20}, {pPage, 3}});
    prog("Junk Drawer", {{pMode, float(Junker)}, {pTouch, 1}, {pT1, 45}, {pT2, 40}, {pLow, 80}, {pPage, 3}});
    prog("Eaten Alive", {{pMode, float(Junker)}, {pTouch, 1}, {pT1, 90}, {pT2, 76}, {pCrinkle, 40}, {pNoiseLvl, 30}, {pPage, 3}});
    prog("Chop Eighths", {{pMode, float(Stutter)}, {pT1, 58}, {pT2, 40}, {pWow, 16}, {pPage, 3}});
    prog("Chop Chaos", {{pMode, float(Stutter)}, {pT1, 96}, {pT2, 92}, {pReverb, 66}, {pPage, 3}});
    prog("Answering Machine", {{pMode, float(Crush)}, {pTouch, 1}, {pT1, 70}, {pT2, 24}, {pHigh, 34}, {pLow, 66}, {pPage, 3}});
    prog("Twelve Bit Memory", {{pMode, float(Crush)}, {pTouch, 1}, {pT1, 90}, {pT2, 58}, {pComp, 50}, {pWow, 18}, {pPage, 3}});
    prog("Slow Rot", {{pMode, float(Rust)}, {pT1, 82}, {pT2, 75}, {pWow, 40}, {pDrop, 26}, {pLow, 68}, {pHigh, 16}, {pPage, 3}});
    prog("Half Speed Ruin", {{pMode, float(Rust)}, {pT1, 90}, {pT2, 62}, {pReverb, 30}, {pDecay, 50}, {pLow, 66}, {pPage, 3}});
    prog("Lost Packets", {{pMode, float(Gaps)}, {pTouch, 1}, {pT1, 55}, {pT2, 10}, {pNoiseLvl, 0}, {pPage, 3}});
    prog("Frosted Glass", {{pMode, float(Gaps)}, {pTouch, 1}, {pT1, 14}, {pT2, 78}, {pFidelity, 1}, {pReverb, 72}, {pDecay, 60}, {pPage, 3}});
    // bent
    prog("Bent: Flat Roller", {{bBend, 1}, {bFlat, 80}, {bSplice, 45}, {pWow, 30}});
    prog("Bent: Slipping Belt", {{bBend, 1}, {bBelt, 75}, {bHead, 40}, {pFlut, 46}, {pLow, 72}});
    prog("Bent: No Bias", {{pTrim, 72}, {bBend, 1}, {bBias, 70}, {pNoiseLvl, 36}, {pHigh, 22}, {pComp, 50}});
    prog("Bent: Dead Erase", {{pTrim, 38}, {bBend, 1}, {bGhost, 68}, {bPrint, 55}, {pLow, 70}, {pReverb, 56}});
}
