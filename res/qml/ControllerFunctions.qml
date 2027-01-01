import QtQml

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

    // "" when nothing is missing
    function missing(device) {
        const ids = device ? (device.missingFunctions || []) : [];
        return ids.map(id => names[id] ? names[id][italian ? 1 : 0] : id).join(", ");
    }

    function notice(device) {
        if (!device)
            return "";
        if (!device.activeMappingName)
            return tr("%1: no mapping for this controller, so its buttons do nothing. Choose one in the Dashboard, under Controllers.", "%1: nessuna mappatura per questa console, quindi i suoi tasti non fanno niente. Scegline una nella Dashboard, in Controller.").arg(device.name);
        const list = missing(device);
        if (list === "")
            return "";
        if (device.missingFunctions.length === 1 && device.missingFunctions[0] === "stems")
            return tr("%1 has no stem buttons. On the screen: mixer button at the top left, then STEM.", "%1 non ha tasti per gli stem. Sullo schermo: tasto mixer in alto a sinistra, poi STEM.").arg(device.name);
        const text = tr("%1 has no buttons for: %2. Use the screen for these.", "%1 non ha tasti per: %2. Per queste funzioni usa lo schermo.").arg(device.name).arg(list);
        if (!device.missingFunctions.includes("stems"))
            return text;
        return text + " " + tr("Stems: mixer button at the top left, then STEM.", "Stem: tasto mixer in alto a sinistra, poi STEM.");
    }
}
