import Mixxx 1.0 as Mixxx
import QtQml
import "StemEqButtons.js" as StemEqButtons

// Tells in words which functions a controller does not have (the ids come from
// controllers/mappingfunctions.cpp). Used by the notice at the connection and by the Dashboard.
QtObject {
    readonly property bool italian: Qt.locale().name.startsWith("it")
    readonly property var names: ({
            "play": ["play", "play"],
            "cue": ["cue", "cue"],
            "sync": ["sync", "sync"],
            "tempo": ["tempo", "tempo"],
            "jog": ["jog wheel", "jog"],
            "hotcues": ["hot cues", "hot cue"],
            "loops": ["loops", "loop"],
            "eq": ["EQ", "EQ"],
            "filter": ["filter", "filtro"],
            "volume": ["volume", "volume"],
            "crossfader": ["crossfader", "crossfader"],
            "headphones": ["headphones", "cuffie"],
            "library": ["library and load", "libreria e LOAD"],
            "effects": ["effects", "effetti"],
            "stems": ["stems", "stem"]
        })

    function tr(english, italianText) {
        return italian ? italianText : english;
    }

    // "stemEq" has its own message (stemEqNotice)
    function missingIds(device) {
        return device ? (device.missingFunctions || []).filter(id => id !== "stemEq" && !(id === "stems" && device.stemEqButton)) : [];
    }

    // The mapping has its own button for "EQ knobs = stems"
    function stemEqOwn(device) {
        return device.activeMappingName !== "" && !device.missingFunctions.includes("stemEq");
    }

    // Any button can be chosen for it: a MIDI controller with EQ knobs
    function stemEqPossible(device) {
        return device.type === Mixxx.ControllerDevice.MIDI && device.activeMappingName !== "" && !stemEqOwn(device) && !device.missingFunctions.includes("eq");
    }

    // Which button turns the EQ knobs into stem volumes, or which one to choose
    function stemEqText(device) {
        if (stemEqOwn(device)) {
            if (device.activeMappingFile.includes("DDJ-200"))
                return tr("%1: hold SHIFT and turn the EQ knobs to set the stems.", "%1: tieni premuto SHIFT e gira le manopole EQ per regolare gli stem.").arg(device.name);
            return tr("%1: hold SMART CFX and turn the EQ knobs to set the stems.", "%1: tieni premuto SMART CFX e gira le manopole EQ per regolare gli stem.").arg(device.name);
        }
        if (!stemEqPossible(device))
            return "";
        if (device.stemEqButton)
            return tr("%1: the button you chose turns the EQ knobs into stem volumes. Press it again for the EQ.", "%1: il tasto che hai scelto fa passare le manopole EQ agli stem. Premilo di nuovo per tornare all'EQ.").arg(device.name);
        const suggested = StemEqButtons.suggested[device.activeMappingFile];
        const text = tr("%1: choose the button that switches the EQ knobs between EQ and stems.", "%1: scegli il tasto per passare le manopole EQ da EQ a stem.").arg(device.name);
        return text + " " + (suggested ? tr("We suggest %1.", "Consigliato: %1.").arg(buttonName(suggested)) : tr("Take one you do not use.", "Prendine uno che non usi."));
    }

    function buttonName(name) {
        return italian ? name.replace("(left deck)", "(deck sinistro)") : name;
    }

    // "" when nothing is missing
    function missing(device) {
        return missingIds(device).map(id => names[id] ? names[id][italian ? 1 : 0] : id).join(", ");
    }

    function notice(device) {
        if (!device)
            return "";
        if (!device.activeMappingName)
            return tr("%1: no mapping for this controller, so its buttons do nothing. Choose one in the Dashboard, under Controllers.", "%1: nessuna mappatura per questa console, quindi i suoi tasti non fanno niente. Scegline una nella Dashboard, in Controller.").arg(device.name);
        const list = missing(device);
        if (list === "")
            return "";
        if (missingIds(device).length === 1 && missingIds(device)[0] === "stems")
            return tr("%1 has no stem buttons. On the screen: mixer button at the top left, then STEM.", "%1 non ha tasti per gli stem. Sullo schermo: tasto mixer in alto a sinistra, poi STEM.").arg(device.name);
        const text = tr("%1 has no buttons for: %2. Use the screen for these.", "%1 non ha tasti per: %2. Per queste funzioni usa lo schermo.").arg(device.name).arg(list);
        if (!device.missingFunctions.includes("stems"))
            return text;
        return text + " " + tr("Stems: mixer button at the top left, then STEM.", "Stem: tasto mixer in alto a sinistra, poi STEM.");
    }
}
