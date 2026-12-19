.pragma library

// First-letter index for a turned "What is it?" class list. Letters follow the list's
// display-name order; digits and non-letters share "#".

function letterKey(displayText) {
    const raw = String(displayText || "").trim()
    if (raw.length === 0)
        return "#"
    // BMP / first code unit is enough for Latin and Cyrillic class names.
    const ch = raw.charAt(0)
    if (!ch)
        return "#"
    // Cased letters (Latin, Cyrillic, …) change under case conversion; digits/symbols do not.
    if (ch.toLowerCase() !== ch.toUpperCase())
        return ch.toLocaleUpperCase()
    return "#"
}

function sortedDisplayTexts(namesMap) {
    const entries = []
    const names = namesMap || {}
    for (const key of Object.keys(names))
        entries.push(String(names[key]))
    entries.sort(function (a, b) {
        if (a < b)
            return -1
        if (a > b)
            return 1
        return 0
    })
    return entries
}

function letterSet(displayTexts) {
    const out = []
    const seen = ({})
    const texts = displayTexts || []
    for (let i = 0; i < texts.length; ++i) {
        const key = letterKey(texts[i])
        if (seen[key])
            continue
        seen[key] = true
        out.push(key)
    }
    return out
}

function letterSetFromNames(namesMap) {
    return letterSet(sortedDisplayTexts(namesMap))
}

function firstIndexForLetter(displayTexts, letter) {
    const want = (letter === "#") ? "#" : String(letter || "").toLocaleUpperCase()
    const texts = displayTexts || []
    for (let i = 0; i < texts.length; ++i) {
        if (letterKey(texts[i]) === want)
            return i
    }
    return -1
}
