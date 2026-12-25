#ifndef TINYMODEL_H
#define TINYMODEL_H

#include <QByteArray>
#include <QList>

// Writes an ONNX file of one operation, so that no model file is needed in the repository.
// The numbers are the field numbers of onnx.proto.
namespace TinyModel {

inline QByteArray varint(quint64 value)
{
    QByteArray bytes;
    do {
        const char low = char(value & 0x7f);
        value >>= 7;
        bytes.append(value ? char(low | char(0x80)) : low);
    } while (value);
    return bytes;
}

inline QByteArray number(int field, quint64 value)
{
    return varint(quint64(field) << 3) + varint(value);
}

inline QByteArray block(int field, const QByteArray &content)
{
    return varint((quint64(field) << 3) | 2) + varint(quint64(content.size())) + content;
}

// A tensor's name, type and shape; the elements are floats unless said otherwise
inline QByteArray tensor(const QByteArray &name, const QList<int> &shape, int elementType = 1)
{
    QByteArray dimensions;
    for (const int size : shape)
        dimensions += block(1, number(1, quint64(size)));
    return block(1, name) + block(2, block(1, number(1, quint64(elementType)) + block(2, dimensions)));
}

// A list of such tensors
inline QByteArray sequence(const QByteArray &name)
{
    return block(1, name) + block(2, block(4, block(1, block(1, number(1, 1)))));
}

inline QByteArray make(const QByteArray &operation, const QByteArray &input, const QByteArray &output)
{
    const QByteArray node = block(1, "picture") + block(2, "result") + block(4, operation);
    const QByteArray graph = block(1, node) + block(2, "tiny") + block(11, input) + block(12, output);
    return number(1, 8) + block(7, graph) + block(8, number(2, 13));
}

// The average of each colour channel: [1, 3, size, size] -> [1, 3, 1, 1]
inline QByteArray averageColour(int size)
{
    return make("GlobalAveragePool", tensor("picture", {1, 3, size, size}), tensor("result", {1, 3, 1, 1}));
}

} // namespace TinyModel

#endif // TINYMODEL_H
