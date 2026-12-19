import QtQuick
import "../../../qml"

// Strip selection keeps its count in step with the strip: a photo that leaves the strip without
// going through Remove (N), such as Remove for the open photo, loses its tick.
Item {
    id: frame

    ListModel { id: strip }

    StripSelection {
        id: selection
        model: strip
    }

    function fill(count) {
        strip.clear()
        for (let row = 0; row < count; row++)
            strip.append({ originalImage: "file:///photos/" + row + ".jpg" })
    }

    function path(row) {
        return "file:///photos/" + row + ".jpg"
    }

    function rowOf(wanted) {
        for (let row = 0; row < strip.count; row++) {
            if (strip.get(row).originalImage === wanted)
                return row
        }
        return -1
    }

    function problems() {
        const out = []
        const photos = 7
        const tickedPhotos = 6
        function expect(label, actual, wanted) {
            if (actual !== wanted)
                out.push(label + ": " + actual + ", expected " + wanted)
        }

        fill(photos)
        selection.start(path(0))
        for (let row = 1; row < tickedPhotos; row++)
            selection.toggle(path(row))
        expect("count after ticking", selection.count, tickedPhotos)

        // Remove for the open photo takes one ticked row out of the model
        strip.remove(rowOf(path(1)))
        expect("count after one ticked photo leaves", selection.count, tickedPhotos - 1)
        expect("removed photo still ticked", selection.isTicked(path(1)), false)
        expect("selection still on", selection.active, true)

        // An unticked photo leaving changes nothing
        strip.remove(rowOf(path(tickedPhotos)))
        expect("count after an unticked photo leaves", selection.count, tickedPhotos - 1)

        // Select all ticks the rows that are in the strip now
        selection.selectAll()
        expect("count after select all", selection.count, strip.count)

        // The strip empties: selection ends
        strip.clear()
        expect("count with an empty strip", selection.count, 0)
        expect("selection on with an empty strip", selection.active, false)

        selection.end()
        return out
    }
}
