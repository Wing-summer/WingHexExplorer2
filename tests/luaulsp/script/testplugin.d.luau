type TestPluginNumeric = number | typeof(int64(0)) | typeof(uint64(0))
type TestPluginText = string | ustring

declare extern type TestPluginObject with
    getV: (self: TestPluginObject) -> number
    value: number
end

declare TestPlugin: {
    testAdd: (left: TestPluginNumeric, right: TestPluginNumeric) -> number,
    definition_echo: ((value: TestPluginNumeric) -> number) & ((value: TestPluginText) -> ustring),
    TestObj: {
        new: (() -> TestPluginObject) & ((value: TestPluginNumeric) -> TestPluginObject),
    },
}
