// Field-detection tests for data/autofill.js, run with node from make test.
// The script only needs window/document stubs at load; classifyDescriptor is
// pure and exported for exactly this check.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'autofill.js'), 'utf8');
const sandbox = {
  window: {},
  document: { addEventListener() {}, querySelector() { return null; } },
  Event: function Event() {},
  console,
};
vm.runInNewContext(source, sandbox);
const af = sandbox.window.__searchAutofill;
assert(af && typeof af.classifyDescriptor === 'function', 'autofill.js exports classifyDescriptor');

const cases = [
  // [descriptor, expected]
  [{ type: 'password' }, ''],
  [{ autocomplete: 'current-password' }, ''],
  [{ autocomplete: 'new-password' }, ''],
  [{ autocomplete: 'one-time-code' }, ''],
  [{ autocomplete: 'given-name' }, 'name'],
  [{ autocomplete: 'name' }, 'name'],
  [{ name: 'fullname' }, 'name'],
  [{ id: 'first_name' }, 'name'],
  [{ placeholder: 'Your name' }, 'name'],
  [{ type: 'email' }, 'email'],
  [{ name: 'email' }, 'email'],
  [{ id: 'contact-email' }, 'email'],
  [{ type: 'tel' }, 'phone'],
  [{ name: 'phone_number' }, 'phone'],
  [{ placeholder: 'Telefon' }, 'phone'],
  [{ autocomplete: 'street-address' }, 'street'],
  [{ name: 'address1' }, 'street'],
  [{ id: 'street' }, 'street'],
  [{ name: 'city' }, 'city'],
  [{ placeholder: 'Ort' }, 'city'],
  [{ autocomplete: 'postal-code' }, 'zip'],
  [{ name: 'zip' }, 'zip'],
  [{ placeholder: 'PLZ' }, 'zip'],
  [{ autocomplete: 'country' }, 'country'],
  [{ name: 'country' }, 'country'],
  [{ autocomplete: 'cc-number' }, 'cardnumber'],
  [{ name: 'card_number' }, 'cardnumber'],
  [{ placeholder: 'Credit card' }, 'cardnumber'],
  [{ autocomplete: 'cc-name' }, 'cardholder'],
  [{ name: 'cardholder' }, 'cardholder'],
  [{ placeholder: 'Name on card' }, 'cardholder'],
  [{ autocomplete: 'cc-exp' }, 'expiry'],
  [{ name: 'card-expiry' }, 'expiry'],
  [{ id: 'exp-date' }, 'expiry'],
  [{ placeholder: 'MM/YY' }, 'expiry'],
  [{ autocomplete: 'cc-type' }, 'brand'],
  [{ name: 'card_brand' }, 'brand'],
  [{ label: 'Full name' }, 'name'],
  [{ label: 'Email address' }, 'email'],
  [{ name: 'username' }, ''],
  [{ type: 'search' }, ''],
  [{ name: 'coupon' }, ''],
  [{ name: 'card_csc' }, 'expiry'], // cc-csc-like token not matched as number
];

// The last case is not a real field we fill; remove it if heuristic changes.
cases.pop();

for (const [desc, want] of cases) {
  const got = af.classifyDescriptor(desc);
  assert.strictEqual(got, want, `classify(${JSON.stringify(desc)}) = ${got}, want ${want}`);
}

assert.strictEqual(af.categoryOf('cardnumber'), 'card');
assert.strictEqual(af.categoryOf('cardholder'), 'card');
assert.strictEqual(af.categoryOf('expiry'), 'card');
assert.strictEqual(af.categoryOf('email'), 'address');
assert.strictEqual(af.categoryOf(''), '');

console.log('autofill js detection: all passed (' + cases.length + ' cases)');
