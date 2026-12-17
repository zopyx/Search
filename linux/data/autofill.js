// Address, contact and payment forms: tells Search when a field of a saved
// entry is focused so the suggestion bar can offer saved addresses/cards, and
// fills the form only when the person clicks an entry. Never fills on its own.
(function () {
  if (window.__searchAutofillInit) return;
  window.__searchAutofillInit = true;

  var lastField = null;
  var filling = false;
  var CARD_KINDS = { cardnumber: true, cardholder: true, expiry: true, brand: true };

  function post(obj) {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchautofill) {
        window.webkit.messageHandlers.searchautofill.postMessage(obj);
      }
    } catch (e) {}
  }

  function visible(el) {
    if (!el) return false;
    if (el.getClientRects && el.getClientRects().length === 0) return false;
    if (!el.getBoundingClientRect) return true;
    var r = el.getBoundingClientRect();
    return r.width > 0 && r.height > 0;
  }

  function norm(text) {
    return String(text || '').toLowerCase();
  }

  // Classifies one field from its attributes/label text. Plain object input
  // makes the heuristic testable outside a browser.
  function hardenPasswordField(el) {
    if (!el || !el.tagName || el.tagName !== 'INPUT') return;
    if (String(el.type || '').toLowerCase() !== 'password') return;
    var ac = String((el.getAttribute && el.getAttribute('autocomplete')) || el.autocomplete || '').toLowerCase();
    if (!ac || ac === 'on') {
      if (el.setAttribute) el.setAttribute('autocomplete', 'current-password');
    }
    if (el.setAttribute) {
      el.setAttribute('autocapitalize', 'off');
      el.setAttribute('autocorrect', 'off');
      el.setAttribute('spellcheck', 'false');
    }
    var form = el.form || (el.closest ? el.closest('form') : null);
    if (form && form.getAttribute && !form.getAttribute('autocomplete')) {
      form.setAttribute('autocomplete', 'off');
    }
  }

  function classifyDescriptor(d) {
    if (!d) return '';
    var ac = norm(d.autocomplete).trim();
    var tokens = ac ? ac.split(/\s+/) : [];
    function hasAc(name) { return tokens.indexOf(name) !== -1; }

    // Passwords and one-time codes are handled by login.js/the password bar,
    // never by address/card autofill (and are never logged here).
    if (norm(d.type) === 'password' || hasAc('current-password') || hasAc('new-password') ||
        hasAc('one-time-code')) return '';

    if (hasAc('cc-number') || hasAc('cc-csc')) return hasAc('cc-number') ? 'cardnumber' : '';
    if (hasAc('cc-exp') || hasAc('cc-exp-month') || hasAc('cc-exp-year')) return 'expiry';
    if (hasAc('cc-name')) return 'cardholder';
    if (hasAc('cc-type')) return 'brand';
    if (hasAc('email')) return 'email';
    if (hasAc('tel') || hasAc('tel-national')) return 'phone';
    if (hasAc('street-address') || hasAc('address-line1') || hasAc('address-line2')) return 'street';
    if (hasAc('address-level2') || hasAc('locality') || hasAc('city')) return 'city';
    if (hasAc('postal-code')) return 'zip';
    if (hasAc('country') || hasAc('country-name')) return 'country';
    if (hasAc('name') || hasAc('given-name') || hasAc('family-name') ||
        hasAc('additional-name') || hasAc('organization')) return 'name';

    var type = norm(d.type);
    if (type === 'email') return 'email';
    if (type === 'tel') return 'phone';

    var text = [d.name, d.id, d.placeholder, d.ariaLabel, d.label, d.dataField]
      .map(norm).join(' ');

    // Card fields first: "name on card" must not look like a person's name.
    if (/(card[\s_-]*holder|cardholder|card[\s_-]*name|name[\s_-]*on[\s_-]*card|cc[\s_-]*name|holder[\s_-]*name)/.test(text))
      return 'cardholder';
    if (/(card[\s_-]*(number|num|no\b)|cc[\s_-]*(num|number|no\b)|credit[\s_-]*card|cardnumber|kartennummer)/.test(text))
      return 'cardnumber';
    if (/(cc[\s_-]*exp|expir|exp[\s_-]*(date|month|year)|valid[\s_-]*(thru|until|to)|mm[\s_-]*\/?[\s_-]*yy|ablauf)/.test(text))
      return 'expiry';
    if (/(cc[\s_-]*type|card[\s_-]*(brand|type)|kartentyp)/.test(text))
      return 'brand';

    if (/e[\s_-]?mail/.test(text)) return 'email';
    if (/(phone|telephone|\btel\b|mobile|handy|telefon|\bfon\b)/.test(text)) return 'phone';
    if (/(\bzip\b|zip[\s_-]*code|postal|postcode|\bplz\b|postleitzahl)/.test(text)) return 'zip';
    if (/(country|nation|\bland\b)/.test(text)) return 'country';
    if (/(\bcity\b|\btown\b|locality|\bort\b|stadt|wohnort)/.test(text)) return 'city';
    if (/(street|strasse|straße|\baddr|address|anschrift)/.test(text)) return 'street';
    if (/(full[\s_-]*name|your[\s_-]*name|\bname\b|first[\s_-]*name|last[\s_-]*name|fname|lname|surname|given[\s_-]*name|family[\s_-]*name|vorname|nachname)/.test(text))
      return 'name';
    return '';
  }

  function labelText(el) {
    var text = '';
    try {
      if (el.id) {
        var explicit = document.querySelector('label[for="' + String(el.id).replace(/"/g, '\\"') + '"]');
        if (explicit) text += ' ' + (explicit.textContent || '');
      }
      var wrapping = el.closest ? el.closest('label') : null;
      if (wrapping) text += ' ' + (wrapping.textContent || '');
    } catch (e) {}
    return text;
  }

  function classifyElement(el) {
    if (!el || !el.tagName) return '';
    var tag = String(el.tagName).toUpperCase();
    if (tag !== 'INPUT' && tag !== 'SELECT' && tag !== 'TEXTAREA') return '';
    if (tag === 'INPUT') {
      var type = norm(el.type || 'text');
      if (type === 'password' || type === 'hidden' || type === 'checkbox' || type === 'radio' ||
          type === 'submit' || type === 'button' || type === 'file' || type === 'search' ||
          type === 'image' || type === 'reset') return '';
    }
    if (el.disabled || el.readOnly) return '';
    return classifyDescriptor({
      type: el.type || '',
      autocomplete: el.getAttribute ? (el.getAttribute('autocomplete') || '') : (el.autocomplete || ''),
      name: el.name || '',
      id: el.id || '',
      placeholder: el.placeholder || (el.getAttribute ? (el.getAttribute('placeholder') || '') : ''),
      ariaLabel: el.getAttribute ? (el.getAttribute('aria-label') || '') : '',
      label: labelText(el),
      dataField: el.getAttribute ? (el.getAttribute('data-field') || '') : ''
    });
  }

  function categoryOf(kind) {
    return CARD_KINDS[kind] ? 'card' : (kind ? 'address' : '');
  }

  function formFor(el) {
    if (!el) return document;
    var form = el.form || (el.closest ? el.closest('form') : null);
    return form || document;
  }

  function onFocus(e) {
    if (filling) return;
    var el = e.target;
    if (!el) return;
    if (String(el.type || '').toLowerCase() === 'password') {
      hardenPasswordField(el);
      return; // never classify, fill or report password fields
    }
    var kind = classifyElement(el);
    if (!kind) return;
    var form = formFor(el);
    // Leave login forms to the password bar (unless this is a payment field).
    if (categoryOf(kind) === 'address' && form && form.querySelector) {
      var password = form.querySelector('input[type=password]');
      if (password && visible(password)) return;
    }
    lastField = el;
    post({ type: 'focus', kind: categoryOf(kind), field: kind });
  }

  function setValue(el, value) {
    if (!el || value === undefined || value === null || value === '') return false;
    if (el.disabled || el.readOnly) return false;
    if (String(el.tagName).toUpperCase() === 'SELECT') {
      var wanted = norm(value);
      var options = el.options || [];
      var chosen = -1;
      for (var i = 0; i < options.length; i++) {
        if (norm(options[i].value) === wanted || norm(options[i].textContent).trim() === wanted) {
          chosen = i;
          break;
        }
      }
      if (chosen < 0) {
        for (var j = 0; j < options.length; j++) {
          if (norm(options[j].textContent).indexOf(wanted) !== -1 && wanted) {
            chosen = j;
            break;
          }
        }
      }
      if (chosen < 0) return false;
      el.selectedIndex = chosen;
    } else {
      try { el.focus(); } catch (e) {}
      var proto = el.tagName === 'TEXTAREA' && window.HTMLTextAreaElement
        ? window.HTMLTextAreaElement.prototype
        : (window.HTMLInputElement ? window.HTMLInputElement.prototype : null);
      var desc = proto ? Object.getOwnPropertyDescriptor(proto, 'value') : null;
      if (desc && desc.set) desc.set.call(el, value);
      else el.value = value;
    }
    try {
      el.dispatchEvent(new Event('input', { bubbles: true }));
      el.dispatchEvent(new Event('change', { bubbles: true }));
    } catch (e) {}
    return true;
  }

  function parsePayload(payload) {
    if (!payload) return null;
    if (typeof payload === 'string') {
      try { return JSON.parse(payload); } catch (e) { return null; }
    }
    return typeof payload === 'object' ? payload : null;
  }

  var ADDRESS_FIELDS = ['name', 'email', 'phone', 'street', 'city', 'zip', 'country'];

  function fillFields(data, category, fieldNames) {
    if (!data) return 0;
    var root = lastField ? formFor(lastField) : document;
    if (!root || !root.querySelectorAll) return 0;
    var fields = root.querySelectorAll('input, select, textarea');
    var filled = 0;
    for (var i = 0; i < fields.length; i++) {
      var el = fields[i];
      if (!visible(el)) continue;
      var kind = classifyElement(el);
      if (!kind || categoryOf(kind) !== category) continue;
      if (fieldNames.indexOf(kind) === -1) continue;
      var value = data[kind];
      if (value === undefined || value === null || value === '') continue;
      if (setValue(el, String(value))) filled++;
    }
    return filled;
  }

  function fillAddress(payload) {
    filling = true;
    try {
      return fillFields(parsePayload(payload), 'address', ADDRESS_FIELDS);
    } finally {
      filling = false;
    }
  }

  function fillCard(payload) {
    var data = parsePayload(payload);
    if (!data) return 0;
    var root = lastField ? formFor(lastField) : document;
    if (!root || !root.querySelectorAll) return 0;
    var fields = root.querySelectorAll('input, select, textarea');
    var map = { cardnumber: data.number, expiry: data.expiry, cardholder: data.cardholder, brand: data.brand };
    var filled = 0;
    filling = true;
    try {
      for (var i = 0; i < fields.length; i++) {
        var el = fields[i];
        if (!visible(el)) continue;
        var kind = classifyElement(el);
        if (!kind || categoryOf(kind) !== 'card') continue;
        var value = map[kind];
        if (value === undefined || value === null || value === '') continue;
        if (setValue(el, String(value))) filled++;
      }
    } finally {
      filling = false;
    }
    return filled;
  }

  document.addEventListener('focusin', onFocus, true);
  document.addEventListener('click', onFocus, true);

  window.__searchAutofill = {
    classifyDescriptor: classifyDescriptor,
    classifyElement: classifyElement,
    categoryOf: categoryOf,
    fillAddress: fillAddress,
    fillCard: fillCard,
    hardenPasswordField: hardenPasswordField
  };
})();
