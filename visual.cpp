#include <SFML/Graphics.hpp>
#include <iostream>
#include <vector>
#include <string>
#include <cmath>
#include <optional>
#include "waitingRoom.h"
#include "visual.h"

#ifdef __APPLE__
#include <objc/runtime.h>
#include <objc/message.h>

// On macOS, opening an SFML window promotes the process to a GUI app that can retain
// frontmost focus after the window closes. Hiding NSApplication on exit returns keyboard
// focus to the terminal; unhiding on entry restores normal window visibility on reopen.
static void sendToSharedApp(const char* selectorName) {
    id nsApp = ((id(*)(id, SEL))objc_msgSend)((id)objc_getClass("NSApplication"),
        sel_registerName("sharedApplication"));
    if (nsApp) {
        ((void(*)(id, SEL, id))objc_msgSend)(nsApp, sel_registerName(selectorName), nullptr);
    }
}
#endif

namespace {

// Stores a rendered patient node's clickable hit-box and pointer to its Patient record
struct ClickablePatient {
    sf::FloatRect bounds; // Screen-space bounding box used for hit-testing mouse clicks
    Patient* patient = nullptr; // Non-owning pointer to the patient record in Hospital
};

// Returns a color reflecting urgency: red (critical), orange (condition >= 7), or blue (otherwise)
sf::Color getPatientColor(const Patient* p) {
    if (!p) return sf::Color(59, 130, 246); // Fallback blue if pointer is null
    if (p->getIsCritical()) {
        return sf::Color(239, 68, 68); // Red indicates critical status
    }
    if (p->getCondition() >= 7) {
        return sf::Color(249, 115, 22); // Orange indicates high condition severity
    }
    return sf::Color(59, 130, 246); // Blue indicates lower or moderate severity
}

// Attempts to load a legible system font across macOS, Windows, and Linux paths
bool loadSystemFont(sf::Font& font) {
    // Ordered list of fallback system font locations
    const std::vector<std::string> fontPaths = {
        "/System/Library/Fonts/Supplemental/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
        "/Library/Fonts/Arial.ttf",
        "C:/Windows/Fonts/arial.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
    };

    // Return true on the first font file that opens successfully
    for (const auto& path : fontPaths) {
        if (font.openFromFile(path)) {
            return true;
        }
    }
    return false; // Caller logs a warning if no font is found
}

} // namespace

void runVisualization(Hospital& hospital) {
#ifdef __APPLE__
    sendToSharedApp("unhide:"); // Undo hide: from any previous visualization session
#endif

    // Create a 1200x800 window capped at 60 FPS for smooth animation and low CPU usage
    sf::RenderWindow window(sf::VideoMode({1200, 800}), "Hospital Waiting Room Simulation (Visual Mode)");
    window.setFramerateLimit(60);

    // Load font once before entering the frame loop
    sf::Font font;
    if (!loadSystemFont(font)) {
        std::cerr << "Warning: Could not load system font; text labels may not render.\n";
    }

    // Auto-run timer state for stepping hours automatically
    bool autoRun = false;
    sf::Clock clock;
    sf::Time elapsedTime = sf::Time::Zero;

    // Track previous office assignments, active glide animations, and selected patient
    std::vector<Patient*> prevAssignedPatients(4, nullptr);
    std::vector<PatientAnimation> activeAnimations;
    Patient* selectedPatient = nullptr;

    // Fixed UI hit-boxes for the advance-hour button and the bottom-right inspector panel
    const sf::FloatRect advanceBtnBounds({950.f, 25.f}, {210.f, 40.f});
    const sf::FloatRect inspectorBounds({620.f, 560.f}, {540.f, 210.f});
    const sf::FloatRect closeInspectorBounds({1125.f, 570.f}, {24.f, 24.f});

    bool quitRequested = false;

    while (window.isOpen() && !quitRequested) {
        // Rebuild clickable hit-boxes each frame to match current layout positions
        std::vector<ClickablePatient> clickablePatients;

        // Read current shift and patient/doctor collections from Hospital
        const int currentShift = Hospital::shiftAt(hospital.getHour());
        const std::vector<Patient*> waitingPatients = hospital.getWaitingPatients();
        const std::vector<Doctor*> allDocs = hospital.getAllDoctors();

        // Lay out waiting-room patients in a wrapped grid on the left panel
        float startX = 70.f;
        float startY = 195.f;
        float xOff = 0.f;
        float yOff = 0.f;
        for (size_t i = 0; i < waitingPatients.size(); ++i) {
            Patient* p = waitingPatients[i];
            clickablePatients.push_back({
                sf::FloatRect({startX + xOff, startY + yOff}, {40.f, 40.f}),
                p
            });
            xOff += 90.f; // Advance horizontally to next slot
            if (xOff >= 450.f) {
                // Wrap to a new row after reaching the right edge of the waiting grid
                xOff = 0.f;
                yOff += 80.f;
            }
        }

        // Filter doctors to only those scheduled on the active shift
        std::vector<Doctor*> activeShiftDocs;
        for (Doctor* doc : allDocs) {
            if (doc->getShift() == currentShift) {
                activeShiftDocs.push_back(doc);
            }
        }

        // Register hit-boxes for patients currently occupying an active office
        float officeX = 620.f;
        float officeY = 130.f;
        for (int i = 0; i < 4; ++i) {
            if (i < static_cast<int>(activeShiftDocs.size())) {
                Doctor* doc = activeShiftDocs[i];
                if (!doc->isAvailable() && doc->getPatient() != nullptr) {
                    clickablePatients.push_back({
                        sf::FloatRect({officeX + 110.f, officeY + 55.f}, {32.f, 32.f}),
                        doc->getPatient()
                    });
                }
            }
            officeY += 108.f; // Step vertically to the next office card
        }

        // Poll all pending SFML 3.0 events for this frame
        while (const std::optional event = window.pollEvent()) {
            if (event->is<sf::Event::Closed>()) {
                // Stop auto-run and request exit back to the console loop
                autoRun = false;
                quitRequested = true;
                break;
            }
            else if (const auto* keyPressed = event->getIf<sf::Event::KeyPressed>()) {
                if (keyPressed->code == sf::Keyboard::Key::Escape || keyPressed->code == sf::Keyboard::Key::Q) {
                    // ESC or Q exits the visualization and returns to the console
                    autoRun = false;
                    quitRequested = true;
                    break;
                }
                else if (keyPressed->code == sf::Keyboard::Key::Space || keyPressed->code == sf::Keyboard::Key::T) {
                    // Step forward one hour manually when auto-run is off
                    if (!autoRun) {
                        hospital.tick();
                    }
                }
                else if (keyPressed->code == sf::Keyboard::Key::R) {
                    // Toggle auto-run mode and reset accumulation clock
                    autoRun = !autoRun;
                    clock.restart();
                    elapsedTime = sf::Time::Zero;
                }
            }
            else if (const auto* mousePressed = event->getIf<sf::Event::MouseButtonPressed>()) {
                if (mousePressed->button == sf::Mouse::Button::Left) {
                    // Convert mouse coordinates to float for FloatRect hit-testing
                    sf::Vector2f mousePos(
                        static_cast<float>(mousePressed->position.x),
                        static_cast<float>(mousePressed->position.y)
                    );

                    if (advanceBtnBounds.contains(mousePos)) {
                        // Clicking the top-right button advances one simulation hour
                        if (!autoRun) {
                            hospital.tick();
                        }
                    }
                    else if (selectedPatient != nullptr && closeInspectorBounds.contains(mousePos)) {
                        // Clicking the 'X' button dismisses the patient inspector
                        selectedPatient = nullptr;
                    }
                    else {
                        // Select clicked patient node; otherwise clear selection if clicking outside panel
                        bool clickedPatient = false;
                        for (const auto& item : clickablePatients) {
                            if (item.bounds.contains(mousePos)) {
                                selectedPatient = item.patient;
                                clickedPatient = true;
                                break;
                            }
                        }
                        if (!clickedPatient && !inspectorBounds.contains(mousePos)) {
                            selectedPatient = nullptr;
                        }
                    }
                }
            }
        }

        if (quitRequested) {
            break;
        }

        // Deselect patient if they were discharged or are no longer in a visible/active spot
        if (selectedPatient != nullptr) {
            bool stillExists = false;
            for (const auto& item : clickablePatients) {
                if (item.patient == selectedPatient) {
                    stillExists = true;
                    break;
                }
            }
            if (!stillExists) {
                selectedPatient = nullptr;
            }
        }

        // In auto-run mode, advance one simulation hour every 1.0 second
        if (autoRun) {
            sf::Time elapsed = clock.restart();
            elapsedTime += elapsed;
            if (elapsedTime >= sf::seconds(1.0f)) {
                hospital.tick();
                elapsedTime = sf::Time::Zero;
            }
        }

        // Clear frame with soft slate background
        window.clear(sf::Color(240, 244, 248));

        // --- TITLE & HEADER ---
        sf::Text titleText(font);
        titleText.setCharacterSize(22);
        titleText.setFillColor(sf::Color(30, 41, 59));
        titleText.setStyle(sf::Text::Bold);
        titleText.setString("Hospital Simulation Dashboard (Visual Mode)");
        titleText.setPosition({40.f, 20.f});
        window.draw(titleText);

        // Quick hotkey and click legend beneath the title
        sf::Text subText(font);
        subText.setCharacterSize(13);
        subText.setFillColor(sf::Color(100, 116, 139));
        subText.setString("[Click Patient] Inspect Info  |  [SPACE] Step Hour  |  [R] Toggle Auto-Run  |  [Q / ESC] Console");
        subText.setPosition({40.f, 48.f});
        window.draw(subText);

        // --- CLOCK & ADVANCE BUTTON ---
        sf::RectangleShape btnBox(advanceBtnBounds.size);
        btnBox.setPosition(advanceBtnBounds.position);
        btnBox.setFillColor(sf::Color(37, 99, 235));
        window.draw(btnBox);

        sf::Text btnText(font);
        btnText.setCharacterSize(14);
        btnText.setFillColor(sf::Color::White);
        btnText.setStyle(sf::Text::Bold);
        btnText.setString("Advance Hour (+1hr)");
        btnText.setPosition({965.f, 36.f});
        window.draw(btnText);

        // Clock box displaying current day, 24-hour time, shift number, and auto-run badge
        sf::RectangleShape clockBox(sf::Vector2f(210.f, 40.f));
        clockBox.setPosition({950.f, 75.f});
        clockBox.setFillColor(sf::Color::White);
        clockBox.setOutlineColor(sf::Color(203, 213, 225));
        clockBox.setOutlineThickness(1.f);
        window.draw(clockBox);

        const int currentHour = hospital.getHour();
        const int day = (currentHour / 24) + 1;
        const int hrOfDay = currentHour % 24;
        const int shiftNow = Hospital::shiftAt(currentHour);

        sf::Text clockText(font);
        clockText.setCharacterSize(14);
        clockText.setFillColor(sf::Color(15, 23, 42));
        clockText.setStyle(sf::Text::Bold);
        clockText.setString(
            "Day " + std::to_string(day) + " - " +
            (hrOfDay < 10 ? "0" : "") + std::to_string(hrOfDay) +
            ":00 (Shift " + std::to_string(shiftNow) + ")" + (autoRun ? " [AUTO]" : "")
        );
        clockText.setPosition({958.f, 87.f});
        window.draw(clockText);

        // --- LEFT HALF: WAITING ROOM ---
        sf::RectangleShape waitingBox(sf::Vector2f(560.f, 640.f));
        waitingBox.setPosition({40.f, 130.f});
        waitingBox.setFillColor(sf::Color::White);
        waitingBox.setOutlineColor(sf::Color(203, 213, 225));
        waitingBox.setOutlineThickness(2.f);
        window.draw(waitingBox);

        sf::Text waitingHeader(font);
        waitingHeader.setCharacterSize(18);
        waitingHeader.setFillColor(sf::Color(15, 23, 42));
        waitingHeader.setStyle(sf::Text::Bold);
        waitingHeader.setString("Waiting Room (" + std::to_string(waitingPatients.size()) + ")");
        waitingHeader.setPosition({60.f, 145.f});
        window.draw(waitingHeader);

        // Render each waiting patient circle, selection outline, and name/condition label
        xOff = 0.f;
        yOff = 0.f;
        for (size_t i = 0; i < waitingPatients.size(); ++i) {
            Patient* p = waitingPatients[i];

            sf::CircleShape node(20.f);
            node.setPosition({startX + xOff, startY + yOff});
            node.setFillColor(getPatientColor(p));
            node.setOutlineColor(p == selectedPatient ? sf::Color(15, 23, 42) : sf::Color::Black);
            node.setOutlineThickness(p == selectedPatient ? 3.f : 1.f);
            window.draw(node);

            sf::Text lbl(font);
            lbl.setCharacterSize(10);
            lbl.setFillColor(sf::Color::Black);
            lbl.setString(p->getName() + "\nC:" + std::to_string(p->getCondition()));
            lbl.setPosition({startX + xOff - 5.f, startY + yOff + 42.f});
            window.draw(lbl);

            xOff += 90.f;
            if (xOff >= 450.f) {
                xOff = 0.f;
                yOff += 80.f;
            }
        }

        // --- RIGHT TOP: 4 DOCTOR OFFICES ---
        officeX = 620.f;
        officeY = 130.f;
        const float officeHeight = 100.f;
        const float officeWidth = 540.f;

        for (int i = 0; i < 4; ++i) {
            sf::RectangleShape officeBox(sf::Vector2f(officeWidth, officeHeight));
            officeBox.setPosition({officeX, officeY});
            officeBox.setFillColor(sf::Color::White);
            officeBox.setOutlineColor(sf::Color(203, 213, 225));
            officeBox.setOutlineThickness(2.f);
            window.draw(officeBox);

            if (i < static_cast<int>(activeShiftDocs.size())) {
                Doctor* doc = activeShiftDocs[i];
                const bool isBusy = !doc->isAvailable();
                Patient* currentPat = isBusy ? doc->getPatient() : nullptr;

                // Start a glide animation when a newly assigned patient enters this office
                if (currentPat != prevAssignedPatients[i] && currentPat != nullptr) {
                    PatientAnimation anim;
                    anim.patientName = currentPat->getName();
                    anim.startPos = sf::Vector2f(300.f, 400.f);
                    anim.targetPos = sf::Vector2f(officeX + 110.f, officeY + 55.f);
                    anim.currentPos = anim.startPos;
                    anim.progress = 0.f;
                    anim.active = true;
                    activeAnimations.push_back(anim);
                }
                prevAssignedPatients[i] = currentPat;

                // Doctor metadata and current treatment status line
                sf::Text docTxt(font);
                docTxt.setCharacterSize(12);
                docTxt.setFillColor(sf::Color::Black);
                const std::string pName = isBusy ? currentPat->getName() : "None";
                const int pCond = isBusy ? currentPat->getCondition() : 0;

                docTxt.setString(
                    "Office " + std::to_string(i + 1) + ": Dr. " + doc->getName() +
                    " (Skill: " + std::to_string(doc->getSkill()) + ", Shift: " + std::to_string(doc->getShift()) + ")\n" +
                    "Status: " + (isBusy ? "Treating " + pName + " (Cond: " + std::to_string(pCond) + ")" : "Available")
                );
                docTxt.setPosition({officeX + 16.f, officeY + 10.f});
                window.draw(docTxt);

                // Green circle representing the doctor in the office
                sf::CircleShape docSprite(14.f);
                docSprite.setPosition({officeX + 40.f, officeY + 56.f});
                docSprite.setFillColor(sf::Color(16, 185, 129));
                window.draw(docSprite);

                // Avoid drawing a duplicate stationary patient circle while the glide animation is active
                bool isCurrentlyAnimating = false;
                for (const auto& anim : activeAnimations) {
                    if (anim.patientName == pName && anim.active) {
                        isCurrentlyAnimating = true;
                        break;
                    }
                }

                if (isBusy && !isCurrentlyAnimating) {
                    sf::CircleShape patSprite(15.f);
                    patSprite.setPosition({officeX + 110.f, officeY + 55.f});
                    patSprite.setFillColor(getPatientColor(currentPat));
                    patSprite.setOutlineColor(currentPat == selectedPatient ? sf::Color(15, 23, 42) : sf::Color::Black);
                    patSprite.setOutlineThickness(currentPat == selectedPatient ? 3.f : 1.f);
                    window.draw(patSprite);

                    sf::Text pLbl(font);
                    pLbl.setCharacterSize(10);
                    pLbl.setFillColor(sf::Color::Black);
                    pLbl.setString(pName + " (C:" + std::to_string(pCond) + ")");
                    pLbl.setPosition({officeX + 150.f, officeY + 65.f});
                    window.draw(pLbl);
                }
            } else {
                // Placeholder text when fewer than four doctors are on the current shift
                sf::Text emptyTxt(font);
                emptyTxt.setCharacterSize(13);
                emptyTxt.setFillColor(sf::Color(148, 163, 184));
                emptyTxt.setString("Doctor Office " + std::to_string(i + 1) + " (No Doctor on Shift)");
                emptyTxt.setPosition({officeX + 16.f, officeY + 20.f});
                window.draw(emptyTxt);
            }

            officeY += 108.f;
        }

        // --- BOTTOM RIGHT: PATIENT HISTORY & INFO INSPECTOR ---
        sf::RectangleShape infoCard(inspectorBounds.size);
        infoCard.setPosition(inspectorBounds.position);
        infoCard.setFillColor(sf::Color::White);
        infoCard.setOutlineColor(sf::Color(203, 213, 225));
        infoCard.setOutlineThickness(2.f);
        window.draw(infoCard);

        if (selectedPatient != nullptr) {
            // Close ('X') button inside the inspector card
            sf::RectangleShape closeBtn(closeInspectorBounds.size);
            closeBtn.setPosition(closeInspectorBounds.position);
            closeBtn.setFillColor(sf::Color(226, 232, 240));
            window.draw(closeBtn);

            sf::Text closeLbl(font);
            closeLbl.setCharacterSize(13);
            closeLbl.setFillColor(sf::Color(30, 41, 59));
            closeLbl.setStyle(sf::Text::Bold);
            closeLbl.setString("X");
            closeLbl.setPosition({closeInspectorBounds.position.x + 7.f, closeInspectorBounds.position.y + 3.f});
            window.draw(closeLbl);

            // Inspector header with selected patient's name
            sf::Text infoHeader(font);
            infoHeader.setCharacterSize(16);
            infoHeader.setFillColor(sf::Color(15, 23, 42));
            infoHeader.setStyle(sf::Text::Bold);
            infoHeader.setString("Patient Record: " + selectedPatient->getName());
            infoHeader.setPosition({inspectorBounds.position.x + 18.f, inspectorBounds.position.y + 14.f});
            window.draw(infoHeader);

            // Compute derived display fields for wait time, doctor assignment, and start/end hours
            const std::string critStatus = selectedPatient->getIsCritical() ? "YES (Critical)" : "No";
            const int waitSoFar = (selectedPatient->getStartTime() >= 0)
                ? (selectedPatient->getStartTime() - selectedPatient->getArrivalTime())
                : (currentHour - selectedPatient->getArrivalTime());
            const std::string docAssigned = selectedPatient->getDoctorName().empty()
                ? "Unassigned"
                : selectedPatient->getDoctorName();
            const std::string startStr = (selectedPatient->getStartTime() >= 0)
                ? std::to_string(selectedPatient->getStartTime())
                : "Not started";
            const std::string dischargeStr = (selectedPatient->getDischargeTime() >= 0)
                ? std::to_string(selectedPatient->getDischargeTime())
                : "Active";

            // Render demographics, severity, wait/arrival metrics, and treatment summary
            sf::Text detailsText(font);
            detailsText.setCharacterSize(12);
            detailsText.setFillColor(sf::Color(51, 65, 85));
            detailsText.setString(
                "Age: " + std::to_string(selectedPatient->getAge()) +
                "   |   Birthday: " + selectedPatient->getBirthday() + "\n" +
                "Condition: " + std::to_string(selectedPatient->getCondition()) +
                " (Initial: " + std::to_string(selectedPatient->getInitialCondition()) + ")" +
                "   |   Critical: " + critStatus + "\n" +
                "Arrival: hr " + std::to_string(selectedPatient->getArrivalTime()) +
                "   |   Critical At: +" + std::to_string(selectedPatient->getCriticalTime()) + " hr" +
                "   |   Wait: " + std::to_string(waitSoFar) + " hr(s)\n" +
                "Doctor: " + docAssigned +
                "   |   Treatment: " + std::to_string(selectedPatient->getTreatmentTime()) + " hr(s)" +
                "   |   Start: " + startStr + "   |   End: " + dischargeStr
            );
            detailsText.setPosition({inspectorBounds.position.x + 18.f, inspectorBounds.position.y + 44.f});
            window.draw(detailsText);
        } else {
            // Default instructions when no patient is currently selected
            sf::Text promptText(font);
            promptText.setCharacterSize(14);
            promptText.setFillColor(sf::Color(100, 116, 139));
            promptText.setString("Click any patient circle in the waiting room or exam room\nto view their name, age, birthday, condition, and visit history.");
            promptText.setPosition({inspectorBounds.position.x + 18.f, inspectorBounds.position.y + 24.f});
            window.draw(promptText);
        }

        // --- INDIVIDUAL ANIMATIONS ---
        // Advance linear interpolation for each active patient glide and erase completed ones
        for (auto it = activeAnimations.begin(); it != activeAnimations.end(); ) {
            it->progress += 0.05f;
            if (it->progress >= 1.0f) {
                it->progress = 1.0f;
                it->active = false;
            }
            it->currentPos.x = it->startPos.x + (it->targetPos.x - it->startPos.x) * it->progress;
            it->currentPos.y = it->startPos.y + (it->targetPos.y - it->startPos.y) * it->progress;

            // Match the animated circle color to the patient's current condition
            sf::Color movingColor(59, 130, 246);
            for (Doctor* doc : allDocs) {
                if (!doc->isAvailable() && doc->getPatient() != nullptr && doc->getPatient()->getName() == it->patientName) {
                    movingColor = getPatientColor(doc->getPatient());
                    break;
                }
            }

            // Draw animated patient circle and floating name tag
            sf::CircleShape movingNode(15.f);
            movingNode.setPosition(it->currentPos);
            movingNode.setFillColor(movingColor);
            movingNode.setOutlineColor(sf::Color::Black);
            movingNode.setOutlineThickness(1.f);
            window.draw(movingNode);

            sf::Text moveLbl(font);
            moveLbl.setCharacterSize(11);
            moveLbl.setFillColor(sf::Color::Black);
            moveLbl.setString(it->patientName);
            moveLbl.setPosition({it->currentPos.x - 5.f, it->currentPos.y - 20.f});
            window.draw(moveLbl);

            if (!it->active) {
                it = activeAnimations.erase(it);
            } else {
                ++it;
            }
        }

        // Present rendered frame to the screen
        window.display();
    }

    // Hide the window and pump remaining events so macOS tears down cleanly without hanging
    window.setVisible(false);
    for (int i = 0; i < 10; ++i) {
        while (window.pollEvent()) {}
        sf::sleep(sf::milliseconds(10));
    }
    window.close();
#ifdef __APPLE__
    sendToSharedApp("hide:"); // Return keyboard focus to the terminal
#endif
    std::cin.clear();
    std::cout << "Visualization closed. Back to the console." << std::endl;
}
